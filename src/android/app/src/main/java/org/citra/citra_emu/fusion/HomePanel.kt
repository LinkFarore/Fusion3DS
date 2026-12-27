// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fusion

import android.animation.ValueAnimator
import android.graphics.Canvas
import android.graphics.RectF
import android.view.MotionEvent
import android.view.View
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.RecyclerView
import kotlin.math.abs
import kotlin.math.floor
import org.citra.citra_emu.R

/** The panel under the tiles with its empty places, and the cursor on the chosen tile. */
class HomePanel private constructor(private val grid: RecyclerView, private val theme: HomeTheme) :
    RecyclerView.ItemDecoration() {
    private val density = grid.resources.displayMetrics.density
    private val manager get() = grid.layoutManager as GridLayoutManager
    private var glow = 1f
    private val animator = ValueAnimator.ofFloat(0f, 1f).apply {
        duration = 450
        addUpdateListener {
            glow = it.animatedValue as Float
            grid.invalidate()
        }
    }

    private var firstRow = 0

    private fun choose(position: Int) {
        if (position == RecyclerView.NO_POSITION || position == chosen) {
            return
        }
        chosen = position
        HomeSound.play(HomeSound.Effect.CURSOR)
        animator.start()
    }

    /** Where the picture of a tile is, below its place in the grid */
    private fun tileOf(child: View, area: RectF) {
        val frame = child.findViewById<View>(R.id.tile_frame)
        val row = frame.parent as View
        val left = child.left + child.translationX + row.left + frame.left
        val top = child.top + child.translationY + row.top + frame.top
        area.set(left, top, left + frame.width, top + frame.height)
    }

    override fun onDraw(canvas: Canvas, parent: RecyclerView, state: RecyclerView.State) {
        val first = parent.getChildAt(0) ?: return
        val position = parent.getChildAdapterPosition(first)
        if (position == RecyclerView.NO_POSITION || first.height == 0) {
            return
        }
        val columns = manager.spanCount
        val left = parent.paddingLeft
        val width = (parent.width - left - parent.paddingRight).toFloat() / columns
        val height = first.height
        // Where the first row is, or would be
        val top = first.top - position / columns * height
        val rows = (state.itemCount + columns - 1) / columns
        val end = maxOf(
            top + rows * height,
            parent.height - parent.paddingBottom
        )
        val edge = 2 * density
        val area = RectF(left - edge, top - edge, parent.width - parent.paddingRight + edge, 0f)
        area.bottom = end + edge
        HomePaint.panel(canvas, area, 20 * density, theme, density)

        val tile = RectF()
        tileOf(first, tile)
        tile.offset(-first.left.toFloat(), -first.top.toFloat())
        // The names of the last row need no room if there are none
        val allRows = floor((end - top + height - tile.bottom) / height).toInt().coerceAtLeast(rows)
        for (place in state.itemCount until allRows * columns) {
            val y = (top + place / columns * height).toFloat()
            if (y < parent.height && y + height > 0) {
                val slot = RectF(tile)
                slot.offset(left + place % columns * width, y)
                HomePaint.slot(canvas, slot, theme)
            }
        }
    }

    override fun onDrawOver(canvas: Canvas, parent: RecyclerView, state: RecyclerView.State) {
        val child = parent.findViewHolderForAdapterPosition(chosen)?.itemView ?: return
        val tile = RectF()
        tileOf(child, tile)
        val inset = tile.width() * (0.045f - 0.03f * (1 - glow))
        tile.inset(inset, inset)
        HomePaint.cursor(canvas, tile, theme, glow)
    }

    companion object {
        /** The 3DS keeps its cursor in its place, too. */
        private var chosen = 0

        fun attach(grid: RecyclerView, theme: HomeTheme) {
            val panel = HomePanel(grid, theme)
            grid.addItemDecoration(panel)
            grid.addOnChildAttachStateChangeListener(
                object : RecyclerView.OnChildAttachStateChangeListener {
                    override fun onChildViewAttachedToWindow(view: View) {
                        view.setOnFocusChangeListener { _, focused ->
                            if (focused) {
                                panel.choose(grid.getChildAdapterPosition(view))
                            }
                        }
                    }

                    override fun onChildViewDetachedFromWindow(view: View) {
                        view.onFocusChangeListener = null
                    }
                }
            )
            grid.addOnItemTouchListener(object : RecyclerView.SimpleOnItemTouchListener() {
                private var x = 0f
                private var y = 0f

                override fun onInterceptTouchEvent(
                    view: RecyclerView,
                    event: MotionEvent
                ): Boolean {
                    when (event.actionMasked) {
                        MotionEvent.ACTION_DOWN -> {
                            x = event.x
                            y = event.y
                        }

                        // Not while the list only moves under the finger
                        MotionEvent.ACTION_UP -> {
                            val near = 12 * panel.density
                            if (view.scrollState == RecyclerView.SCROLL_STATE_IDLE &&
                                abs(event.x - x) < near &&
                                abs(event.y - y) < near
                            ) {
                                view.findChildViewUnder(event.x, event.y)?.let {
                                    panel.choose(view.getChildAdapterPosition(it))
                                }
                            }
                        }
                    }
                    return false
                }
            })
            grid.addOnScrollListener(object : RecyclerView.OnScrollListener() {
                override fun onScrolled(view: RecyclerView, dx: Int, dy: Int) {
                    val row = panel.manager.findFirstVisibleItemPosition() / panel.manager.spanCount
                    if (row != panel.firstRow) {
                        panel.firstRow = row
                        if (dy != 0) {
                            HomeSound.play(HomeSound.Effect.SCROLL)
                        }
                    }
                }
            })
        }
    }
}
