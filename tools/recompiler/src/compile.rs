//! compiles the generated C into a shared lib for hosts or a static one programs link in
//! one compiler per core as long as memory holds out

use std::path::{Path, PathBuf};
use std::process::{Command, ExitStatus, Stdio};
use std::sync::{Condvar, Mutex};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::time::Duration;

/// floats must round exactly like the interpreter, so nothing gets fused into a multiply add
const FLAGS: &[&str] = &["-O2", "-ffp-contract=off", "-fno-math-errno", "-w"];
/// stuff that only matters for ELF and Mach O, windows compilers refuse or ignore it
const UNIX_FLAGS: &[&str] = &["-fPIC", "-fvisibility=hidden"];

/// some distributions turn these on for everything, they put checks and markers in every function and
/// guard against nothing here, the code only runs addresses it looked up
#[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
const PLAIN_FLAGS: &[&str] = &["-fcf-protection=none", "-fno-stack-protector"];
#[cfg(not(any(target_arch = "x86", target_arch = "x86_64")))]
const PLAIN_FLAGS: &[&str] = &["-fno-stack-protector"];

/// gcc collects garbage way less often on a box w/ lots of RAM, then one generated file peaked at 7.8 GB instead of 4.8
const GCC_FLAGS: &[&str] = &["--param", "ggc-min-expand=20", "--param", "ggc-min-heapsize=65536"];

/// roughly how many bytes a compiler peaks at per byte of generated C, gcc 16 w/ a whole file of funcs in memory took ~450 for a 2.9 MB one
const MEMORY_PER_BYTE: u64 = 600;

/// memory to leave for everything else
const RESERVE: u64 = 1 << 30;

/// what progress hears after each file (done, total), answers whether to go on
pub type Progress<'a> = &'a (dyn Fn(usize, usize) -> bool + Sync);

/// set to end the compilers that run right now and start no more, for a program that wants to quit
pub static ABORT: AtomicBool = AtomicBool::new(false);

/// how many compilers may run at once, less while a game is played. one always may
pub static AT_MOST: AtomicUsize = AtomicUsize::new(usize::MAX);

/// whether compilers may run by now, before that a program that wants to quit leaves nothing behind
/// set before ABORT is read, and read after ABORT is set, so one of the two always notices
pub static STARTED: AtomicBool = AtomicBool::new(false);

/// waits for a compiler, or ends it when ABORT gets set
fn wait(command: &mut Command) -> std::io::Result<ExitStatus> {
    let mut child = command.spawn()?;
    use_fast_cores(Some(&child));
    loop {
        if let Some(status) = child.try_wait()? {
            return Ok(status);
        }
        if ABORT.load(Ordering::Relaxed) {
            let _ = child.kill();
            return child.wait();
        }
        std::thread::sleep(Duration::from_millis(20));
    }
}

/// lets child run on the fast cores too, or this process when there's none
/// windows keeps programs that aren't in front to the slow ones on cpus that have both, then a build takes three times as long
/// a game played meanwhile still goes first, its priority is higher
/// children don't get it from this process, so every compiler needs it
#[cfg(windows)]
pub fn use_fast_cores(child: Option<&std::process::Child>) {
    use std::ffi::c_void;
    use std::os::windows::io::AsRawHandle;
    const POWER_THROTTLING: i32 = 4;
    const EXECUTION_SPEED: u32 = 1;
    /// PROCESS_POWER_THROTTLING_STATE
    #[repr(C)]
    struct State {
        version: u32,
        what: u32,
        throttle: u32,
    }
    #[link(name = "kernel32")]
    unsafe extern "system" {
        fn GetCurrentProcess() -> *mut c_void;
        fn SetProcessInformation(process: *mut c_void, class: i32, information: *const c_void, length: u32) -> i32;
    }
    let state = State { version: 1, what: EXECUTION_SPEED, throttle: 0 };
    // safe bc State is laid out like the system's struct, and the handle is open as long as child
    // older windows doesn't know this and says no, then nothing changes
    unsafe {
        let process = child.map_or_else(|| GetCurrentProcess(), |child| child.as_raw_handle());
        SetProcessInformation(process, POWER_THROTTLING, (&raw const state).cast(), std::mem::size_of::<State>() as u32);
    }
}

#[cfg(not(windows))]
pub fn use_fast_cores(_: Option<&std::process::Child>) {}

/// did the system end it, as Android and Linux do to big programs when memory runs out
#[cfg(unix)]
fn killed(status: &std::io::Result<ExitStatus>) -> bool {
    use std::os::unix::process::ExitStatusExt;
    status.as_ref().is_ok_and(|status| status.signal() == Some(libc::SIGKILL))
}

#[cfg(not(unix))]
fn killed(_: &std::io::Result<ExitStatus>) -> bool {
    false
}

/// how often something the system ended gets another go, and how long to wait before
const RETRIES: usize = 5;
const RETRY_PAUSE: Duration = Duration::from_secs(3);

/// runs what command makes, again when the system ended it
fn wait_again(mut command: impl FnMut() -> Command) -> std::io::Result<ExitStatus> {
    let mut status = wait(&mut command());
    for _ in 0..RETRIES {
        if !killed(&status) || ABORT.load(Ordering::Relaxed) {
            break;
        }
        std::thread::sleep(RETRY_PAUSE);
        status = wait(&mut command());
    }
    status
}

/// ends the compilers and what they started, like clang's linker, when this process ends in any way
/// ABORT only reaches what runs directly, and nothing at all runs after a kill
#[cfg(windows)]
pub fn end_with_this_process() {
    use std::ffi::c_void;
    /// JOBOBJECT_EXTENDED_LIMIT_INFORMATION
    #[repr(C)]
    struct Limits {
        times: [i64; 2],
        flags: u32,
        working_set: [usize; 2],
        active_processes: u32,
        affinity: usize,
        priority: [u32; 2],
        io: [u64; 6],
        memory: [usize; 4],
    }
    const EXTENDED_LIMIT_INFORMATION: i32 = 9;
    const KILL_ON_JOB_CLOSE: u32 = 0x2000;
    #[link(name = "kernel32")]
    unsafe extern "system" {
        fn CreateJobObjectW(attributes: *const c_void, name: *const u16) -> *mut c_void;
        fn SetInformationJobObject(job: *mut c_void, class: i32, information: *const c_void, length: u32) -> i32;
        fn AssignProcessToJobObject(job: *mut c_void, process: *mut c_void) -> i32;
        fn GetCurrentProcess() -> *mut c_void;
    }
    // safe bc Limits is laid out like the system's struct
    // the job's handle stays open on purpose, the system closes it when this process is gone and ends the rest
    unsafe {
        let job = CreateJobObjectW(std::ptr::null(), std::ptr::null());
        if job.is_null() {
            return;
        }
        let mut limits: Limits = std::mem::zeroed();
        limits.flags = KILL_ON_JOB_CLOSE;
        let length = std::mem::size_of::<Limits>() as u32;
        if SetInformationJobObject(job, EXTENDED_LIMIT_INFORMATION, (&raw const limits).cast(), length) != 0 {
            AssignProcessToJobObject(job, GetCurrentProcess());
        }
    }
}

#[cfg(not(windows))]
pub fn end_with_this_process() {}

/// a C compiler, the program plus args that go first (none for gcc, cc for zig, whose compiler is zig cc)
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Compiler {
    pub program: PathBuf,
    pub leading: Vec<String>,
}

impl Compiler {
    pub fn new(program: impl Into<PathBuf>, leading: &[&str]) -> Compiler {
        Compiler { program: program.into(), leading: leading.iter().map(|arg| arg.to_string()).collect() }
    }

    /// whatever CC names, else the first usual one that runs
    /// on windows MinGW's gcc comes first, it links a DLL w/ nothing else installed
    pub fn find() -> Option<Compiler> {
        if let Some(named) = std::env::var("CC").ok().filter(|named| !named.trim().is_empty()) {
            return Some(Compiler::named(&named));
        }
        let compilers: &[&str] = if cfg!(windows) { &["gcc", "clang", "cc"] } else { &["cc", "gcc", "clang"] };
        compilers.iter().map(|name| Compiler::new(name, &[])).find(Compiler::runs)
    }

    /// what CC holds, a program or a program plus leading args split by spaces, like zig cc
    fn named(value: &str) -> Compiler {
        if Path::new(value).exists() {
            return Compiler::new(value, &[]);
        }
        let mut words = value.split_whitespace();
        let program = words.next().unwrap_or(value);
        Compiler { program: program.into(), leading: words.map(str::to_owned).collect() }
    }

    /// does it run, asked for its version
    pub fn runs(&self) -> bool {
        self.command().arg("--version").stdout(Stdio::null()).stderr(Stdio::null()).status().is_ok_and(|s| s.success())
    }

    /// a command that runs it, leading args included
    fn command(&self) -> Command {
        let mut command = Command::new(&self.program);
        command.args(&self.leading);
        command
    }

    /// is it gcc, the others refuse its garbage options
    fn is_gcc(&self) -> bool {
        let output = self.command().arg("--version").output();
        output.is_ok_and(|output| String::from_utf8_lossy(&output.stdout).contains("Free Software Foundation"))
    }

    /// how it's called, for messages
    pub fn describe(&self) -> String {
        std::iter::once(self.program.display().to_string()).chain(self.leading.iter().cloned()).collect::<Vec<_>>().join(" ")
    }
}

/// makes command run below normal priority so a game being played keeps the cpu while it compiles
#[cfg(unix)]
fn lower(command: &mut Command) {
    use std::os::unix::process::CommandExt;
    // safe bc setpriority is fine to call between fork and exec
    unsafe {
        command.pre_exec(|| {
            libc::setpriority(libc::PRIO_PROCESS, 0, 19);
            Ok(())
        });
    }
}

#[cfg(windows)]
fn lower(command: &mut Command) {
    use std::os::windows::process::CommandExt;
    const BELOW_NORMAL_PRIORITY_CLASS: u32 = 0x0000_4000;
    command.creation_flags(BELOW_NORMAL_PRIORITY_CLASS);
}

#[cfg(not(any(unix, windows)))]
fn lower(_: &mut Command) {}

/// memory the system can spare, MemAvailable on linux, free physical memory on windows and free and inactive pages on a mac, or none if it can't tell
fn spare_memory() -> Option<u64> {
    #[cfg(any(target_os = "linux", target_os = "android"))]
    {
        let info = std::fs::read_to_string("/proc/meminfo").ok()?;
        let line = info.lines().find(|line| line.starts_with("MemAvailable:"))?;
        let kib: u64 = line.split_whitespace().nth(1)?.parse().ok()?;
        Some(kib * 1024)
    }
    #[cfg(windows)]
    {
        #[repr(C)]
        struct MemoryStatus {
            length: u32,
            load: u32,
            total_physical: u64,
            available_physical: u64,
            total_page_file: u64,
            available_page_file: u64,
            total_virtual: u64,
            available_virtual: u64,
            available_extended_virtual: u64,
        }
        #[link(name = "kernel32")]
        unsafe extern "system" {
            fn GlobalMemoryStatusEx(status: *mut MemoryStatus) -> i32;
        }
        // safe bc the struct is MEMORYSTATUSEX w/ its length filled in
        unsafe {
            let mut status: MemoryStatus = std::mem::zeroed();
            status.length = std::mem::size_of::<MemoryStatus>() as u32;
            (GlobalMemoryStatusEx(&mut status) != 0).then_some(status.available_physical)
        }
    }
    #[cfg(target_os = "macos")]
    {
        const HOST_VM_INFO64: i32 = 4;
        // fields of vm_statistics64 in their first revision, counted in u32s. later ones only add to the end
        const COUNT: u32 = 38;
        const FREE: usize = 0;
        const INACTIVE: usize = 2;
        unsafe extern "C" {
            fn mach_host_self() -> u32;
            fn host_statistics64(host: u32, flavor: i32, info: *mut u32, count: *mut u32) -> i32;
            fn getpagesize() -> i32;
        }
        // safe bc it writes no more than count says, and u64s line it up like the struct
        unsafe {
            let mut info = [0u64; COUNT as usize / 2];
            let mut count = COUNT;
            let pages: *mut u32 = info.as_mut_ptr().cast();
            (host_statistics64(mach_host_self(), HOST_VM_INFO64, pages, &mut count) == 0)
                .then(|| (*pages.add(FREE) as u64 + *pages.add(INACTIVE) as u64) * getpagesize() as u64)
        }
    }
    #[cfg(not(any(target_os = "linux", target_os = "android", target_os = "macos", windows)))]
    None
}

/// the compiler to build with, the given one or else whatever find() picks, if it runs
pub fn check(given: Option<&Compiler>) -> Result<Compiler, String> {
    let compiler = given.cloned().or_else(Compiler::find);
    if let Some(compiler) = compiler.as_ref().filter(|compiler| compiler.runs()) {
        return Ok(compiler.clone());
    }
    let name = compiler.map(|compiler| compiler.describe()).unwrap_or_else(|| if cfg!(windows) { "gcc" } else { "cc" }.to_owned());
    let suggestion = if cfg!(windows) {
        "install MinGW-w64's gcc, from MSYS2 or WinLibs, or LLVM's clang"
    } else {
        "install one such as gcc or clang"
    };
    Err(format!("there is no C compiler ({name}), {suggestion}, or name it in CC"))
}

/// compiles sources (names inside dir) and links them into library, telling progress after each one
/// in the background compilers run below normal priority and leave a core
pub fn compile(
    compiler: &Compiler,
    dir: &Path,
    sources: &[String],
    library: &Path,
    progress: Progress,
    background: bool,
) -> Result<(), String> {
    shared(compiler, &objects(compiler, dir, sources, progress, background)?, library)
}

/// compiles sources (names inside dir) each into an object next to it, stopping when progress says so
/// a compiler starts once spare memory holds what it'll likely take, and one always runs
/// so a low memory box builds slower instead of going oom
pub fn objects(
    compiler: &Compiler,
    dir: &Path,
    sources: &[String],
    progress: Progress,
    background: bool,
) -> Result<Vec<PathBuf>, String> {
    STARTED.store(true, Ordering::SeqCst);
    if ABORT.load(Ordering::SeqCst) {
        return Err("stopped".to_owned());
    }
    let gcc = compiler.is_gcc();
    let cores = std::thread::available_parallelism().map_or(4, |n| n.get());
    let jobs = if background { cores.saturating_sub(1).max(1) } else { cores };
    let budget = spare_memory().map(|spare| spare.saturating_sub(RESERVE));
    let needs: Vec<u64> =
        sources.iter().map(|source| std::fs::metadata(dir.join(source)).map_or(0, |m| m.len()) * MEMORY_PER_BYTE).collect();
    // biggest first, so none of them starts last and holds the others up
    let mut order: Vec<usize> = (0..sources.len()).collect();
    order.sort_by_key(|&i| std::cmp::Reverse(needs[i]));

    // what compiles one source
    let command = |index: usize| {
        let path = dir.join(&sources[index]);
        let mut command = compiler.command();
        if background {
            lower(&mut command);
        }
        command
            .args(FLAGS)
            .args(PLAIN_FLAGS)
            // more flags to try out, split by spaces
            .args(std::env::var("RECOMP_CFLAGS").unwrap_or_default().split_whitespace())
            .args(if gcc { GCC_FLAGS } else { &[] })
            .args(if cfg!(windows) { &[][..] } else { UNIX_FLAGS })
            .arg("-I")
            .arg(dir)
            .arg("-c")
            .arg(&path)
            .arg("-o")
            .arg(path.with_extension("o"));
        command
    };

    // next in order to start, plus memory and compilers in use
    let state = Mutex::new((0usize, 0u64, 0usize));
    let freed = Condvar::new();
    let done = AtomicUsize::new(0);
    let stopped = AtomicBool::new(false);
    let failures = Mutex::new(Vec::new());
    let again = Mutex::new(Vec::new());
    std::thread::scope(|scope| {
        for _ in 0..jobs {
            scope.spawn(|| loop {
                let index = {
                    let mut state = state.lock().unwrap();
                    loop {
                        let (next, using, running) = *state;
                        if stopped.load(Ordering::Relaxed) || ABORT.load(Ordering::Relaxed) || next == order.len() {
                            break None;
                        }
                        let index = order[next];
                        let may_run = running < AT_MOST.load(Ordering::Relaxed)
                            && budget.is_none_or(|budget| using + needs[index] <= budget);
                        if running == 0 || may_run {
                            *state = (next + 1, using + needs[index], running + 1);
                            break Some(index);
                        }
                        // not only until one ends, AT_MOST can change too
                        state = freed.wait_timeout(state, Duration::from_secs(1)).unwrap().0;
                    }
                };
                let Some(index) = index else { break };
                let status = wait(&mut command(index));
                let ended_early = killed(&status);
                if ended_early {
                    again.lock().unwrap().push(index);
                } else if !status.as_ref().is_ok_and(|s| s.success()) {
                    println!("{} did not compile, {status:?}", sources[index]);
                    failures.lock().unwrap().push(sources[index].clone());
                }
                if !ended_early && !progress(done.fetch_add(1, Ordering::Relaxed) + 1, sources.len()) {
                    stopped.store(true, Ordering::Relaxed);
                }
                let mut state = state.lock().unwrap();
                state.1 -= needs[index];
                state.2 -= 1;
                freed.notify_all();
            });
        }
    });
    if stopped.into_inner() || ABORT.load(Ordering::Relaxed) {
        return Err("stopped".to_owned());
    }
    let mut failures = failures.into_inner().unwrap();
    // one at a time now, that takes the least memory
    for index in again.into_inner().unwrap() {
        println!("the system ended the compiler of {}, trying again", sources[index]);
        let status = wait_again(|| command(index));
        if ABORT.load(Ordering::Relaxed) {
            return Err("stopped".to_owned());
        }
        if killed(&status) {
            return Err(format!("the system ended the compiler, memory may have run out ({})", sources[index]));
        }
        if !status.is_ok_and(|s| s.success()) {
            failures.push(sources[index].clone());
        }
        if !progress(done.fetch_add(1, Ordering::Relaxed) + 1, sources.len()) {
            return Err("stopped".to_owned());
        }
    }
    if !failures.is_empty() {
        return Err(format!("{} failed to compile, {}", failures.len(), failures.join(" ")));
    }
    Ok(sources.iter().map(|source| dir.join(source).with_extension("o")).collect())
}

/// links objects into a shared lib, on windows gcc's runtime goes in too so the DLL needs no buddies
pub fn shared(compiler: &Compiler, objects: &[PathBuf], library: &Path) -> Result<(), String> {
    let library = std::path::absolute(library).map_err(|e| format!("linking failed, {e}"))?;
    let static_runtime = cfg!(windows) && compiler.is_gcc();
    let status = wait_again(|| {
        let mut command = compiler.command();
        if static_runtime {
            command.arg("-static-libgcc");
        }
        let objects = from_folder(&mut command, objects);
        command.arg("-shared").arg("-o").arg(&library).args(objects);
        command
    });
    if ABORT.load(Ordering::Relaxed) {
        return Err("stopped".to_owned());
    }
    finished(status, "linking")
}

/// runs command in the folder the objects are all in and names them from there, full paths when they're not in one
/// a windows command line holds 32767 chars, which the full paths of MH3U's or Pokemon Sun's 600 objects blow past
fn from_folder(command: &mut Command, objects: &[PathBuf]) -> Vec<PathBuf> {
    let folder = objects.first().and_then(|object| object.parent()).filter(|folder| !folder.as_os_str().is_empty());
    match folder.filter(|folder| objects.iter().all(|object| object.parent() == Some(*folder))) {
        Some(folder) => {
            command.current_dir(folder);
            objects.iter().map(|object| object.file_name().map_or_else(|| object.clone(), PathBuf::from)).collect()
        }
        None => objects.to_vec(),
    }
}

/// what a tool's run came to, an error saying why when it failed
fn finished(status: std::io::Result<ExitStatus>, what: &str) -> Result<(), String> {
    match status {
        Ok(status) if status.success() => Ok(()),
        Ok(status) => Err(format!("{what} failed, {status}")),
        Err(error) => Err(format!("{what} failed, {error}")),
    }
}

/// puts objects into a static lib
pub fn archive(objects: &[PathBuf], library: &Path) -> Result<(), String> {
    // ar adds to what's there, which could hold objects no longer built
    if library.exists() {
        std::fs::remove_file(library).map_err(|e| format!("could not replace {}, {e}", library.display()))?;
    }
    let ar = std::env::var("AR")
        .ok()
        .filter(|name| !name.is_empty())
        .or_else(|| ["ar", "llvm-ar"].into_iter().find(|tool| Compiler::new(tool, &[]).runs()).map(str::to_owned))
        .unwrap_or_else(|| "ar".to_owned());
    let library = std::path::absolute(library).map_err(|e| format!("archiving failed, {e}"))?;
    let mut command = Command::new(&ar);
    let objects = from_folder(&mut command, objects);
    finished(command.arg("rcs").arg(library).args(objects).status(), "archiving")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cc_names_a_program_and_what_goes_before_the_rest() {
        assert_eq!(Compiler::named("zig cc"), Compiler::new("zig", &["cc"]));
        assert_eq!(Compiler::named("gcc"), Compiler::new("gcc", &[]));
        // a program that's there stays whole, spaces and all
        let dir = std::env::temp_dir().join(format!("3dsrecomp cc {}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let program = dir.join("my cc");
        std::fs::write(&program, b"").unwrap();
        assert_eq!(Compiler::named(program.to_str().unwrap()), Compiler::new(&program, &[]));
        std::fs::remove_dir_all(dir).unwrap();
    }

    /// a big game's objects link however long their paths are, on windows too (32767 char command lines lol)
    #[test]
    fn objects_link_however_long_their_paths_are() {
        let Some(compiler) = Compiler::find() else { return };
        let folder = format!("3dsrecomp {}{}", "a folder with a long name ".repeat(3), std::process::id());
        let dir = std::env::temp_dir().join(folder);
        std::fs::create_dir_all(&dir).unwrap();
        let sources: Vec<String> = (0..400).map(|i| format!("code{i:03}.c")).collect();
        for (i, source) in sources.iter().enumerate() {
            std::fs::write(dir.join(source), format!("int f{i}(void) {{ return {i}; }}\n")).unwrap();
        }
        let length: usize = sources.iter().map(|source| dir.join(source).with_extension("o").as_os_str().len() + 1).sum();
        assert!(length > 32_767, "the whole paths would not fit on a command line on Windows");
        let library = dir.join(if cfg!(windows) { "many.dll" } else { "libmany.so" });
        compile(&compiler, &dir, &sources, &library, &|_, _| true, false).unwrap();
        assert!(library.exists());
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn a_compiler_that_does_not_run_is_turned_down() {
        let error = check(Some(&Compiler::new("/nowhere/cc", &[]))).unwrap_err();
        assert!(error.starts_with("there is no C compiler (/nowhere/cc)"), "{error}");
    }

    /// a compiler the system ended gets another go, one that always ends that way is reported
    #[cfg(unix)]
    #[test]
    fn a_compiler_the_system_ended_runs_again() {
        use std::os::unix::fs::PermissionsExt;
        let Some(real) = Compiler::find() else { return };
        let dir = std::env::temp_dir().join(format!("3dsrecomp killed {}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let program = dir.join("cc");
        let mark = dir.join("mark");
        let script = format!(
            "#!/bin/sh\n[ \"$1\" = --version ] || [ -e '{0}' ] || {{ touch '{0}'; kill -9 $$; }}\nexec {1} \"$@\"\n",
            mark.display(),
            real.describe()
        );
        std::fs::write(&program, script).unwrap();
        std::fs::set_permissions(&program, std::fs::Permissions::from_mode(0o755)).unwrap();
        std::fs::write(dir.join("a.c"), "int a(void) { return 1; }\n").unwrap();
        let library = dir.join("liba.so");
        compile(&Compiler::new(&program, &[]), &dir, &["a.c".to_owned()], &library, &|_, _| true, false).unwrap();
        assert!(mark.exists() && library.exists());
        std::fs::remove_dir_all(dir).unwrap();
    }
}
