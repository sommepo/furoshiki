// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.animation.Animator
import android.animation.AnimatorListenerAdapter
import android.animation.ObjectAnimator
import android.animation.ValueAnimator
import android.content.Context
import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.view.View
import android.view.animation.PathInterpolator

/**
 * How what is drawn outside the home page comes and goes: menus and panels, the drawer of keys, the
 * line and the backlog on a second display. The page has the same numbers as CSS variables
 * (front.css: --ease, --in, --out, --rise), and MotionTest compares the two.
 *
 * Only positions, clips and opacity change from frame to frame, never a view's size, so that no
 * frame lays anything out. With the system's animations or Reduce motion off ([on]) everything is
 * where it should be at once.
 */
object Motion {
    val EASE = floatArrayOf(.2f, .8f, .2f, 1f)
    const val IN_MS = 220L
    const val OUT_MS = 160L

    /** How far a sheet rises as it comes, in dp. */
    const val RISE_DP = 10f

    val ease = PathInterpolator(EASE[0], EASE[1], EASE[2], EASE[3])

    /** Whether things move at all. */
    fun on(context: Context): Boolean = MarkGlide.animationsOn(context)

    private fun rise(view: View) = RISE_DP * view.resources.displayMetrics.density

    /** [view] comes into sight: it slides from [from] pixels below its place (above: negative) as it fades in. */
    fun slideIn(view: View, from: Float = rise(view), fade: Boolean = true) {
        view.animate().cancel()
        view.visibility = View.VISIBLE
        if (!on(view.context)) {
            view.translationY = 0f
            view.alpha = 1f
            return
        }
        view.translationY = from
        view.alpha = if (fade) 0f else 1f
        view.animate().translationY(0f).alpha(1f).setDuration(IN_MS).setInterpolator(ease).withEndAction(null).start()
    }

    /** The reverse: [view] slides [to] pixels away as it fades, and [end] is called once it is out of sight. */
    fun slideOut(view: View, to: Float = rise(view), fade: Boolean = true, end: () -> Unit) {
        view.animate().cancel()
        if (!on(view.context)) {
            view.translationY = to
            end()
            return
        }
        view.animate().translationY(to).alpha(if (fade) 0f else 1f).setDuration(OUT_MS).setInterpolator(ease).withEndAction(end).start()
    }

    /** [view] and all in it goes dark, though not black, or is lit again: slowly down, at once up. */
    fun dim(view: View, dark: Boolean) {
        val veil = view.foreground as? ColorDrawable ?: ColorDrawable(Color.BLACK).also { it.alpha = 0; view.foreground = it }
        val to = if (dark) DIMMED else 0
        if (!on(view.context)) {
            veil.alpha = to
            return
        }
        ObjectAnimator.ofInt(veil, "alpha", to).apply {
            setAutoCancel(true)
            duration = if (dark) DIM_MS else IN_MS
            start()
        }
    }

    private const val DIM_MS = 900L

    /** The veil's alpha, of 255. */
    private const val DIMMED = 184

    /** [view] fades in where it stands. */
    fun fadeIn(view: View) = slideIn(view, 0f)

    /** [view] fades out where it stands, and [end] is called once it has. */
    fun fadeOut(view: View, end: () -> Unit) = slideOut(view, 0f, end = end)
}

/**
 * An edge that moves: how much of something is in sight, in pixels. [moved] is called with each
 * place on the way; one sent elsewhere halfway goes on from where it is.
 */
class MovingEdge(private val context: Context, private val moved: (Float) -> Unit) {
    private var animator: ValueAnimator? = null

    /** Where it is now. */
    var at = 0f
        private set

    /** Where it goes. */
    var target = 0f
        private set

    val moving: Boolean get() = animator != null

    /** Goes to [to]; at once unless [glide]. [end] is called on arrival, not when it is sent elsewhere first. */
    fun go(to: Float, glide: Boolean = true, end: () -> Unit = {}) {
        if (glide && moving && to == target) return
        animator?.let { it.removeAllListeners(); it.removeAllUpdateListeners(); it.cancel() }
        animator = null
        target = to
        if (!glide || at == to || !Motion.on(context)) {
            at = to
            moved(at)
            end()
            return
        }
        animator = ValueAnimator.ofFloat(at, to).apply {
            duration = if (to > at) Motion.IN_MS else Motion.OUT_MS
            interpolator = Motion.ease
            addUpdateListener {
                at = it.animatedValue as Float
                moved(at)
            }
            addListener(object : AnimatorListenerAdapter() {
                override fun onAnimationEnd(animation: Animator) {
                    animator = null
                    end()
                }
            })
            start()
        }
    }

    /** Says again where it is: what follows it has another size now. */
    fun again() = moved(at)

    /** Stops where it is going, at once: its view leaves the screen. */
    fun settle() = go(target, glide = false)
}
