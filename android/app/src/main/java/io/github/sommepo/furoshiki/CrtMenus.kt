// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import android.app.Activity
import android.app.Application
import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.PixelFormat
import android.graphics.RectF
import android.graphics.RenderEffect
import android.graphics.RuntimeShader
import android.graphics.Shader
import android.graphics.drawable.Drawable
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.MotionEvent
import android.view.View
import androidx.annotation.RequiresApi
import io.github.sommepo.furoshiki.reader.ReaderSettings
import io.github.sommepo.furoshiki.reader.ui.CrtNative
import io.github.sommepo.furoshiki.reader.ui.CrtSettings
import java.util.WeakHashMap
import kotlin.math.roundToInt

/**
 * The CRT filter over the app's own screens (Settings, Display, CRT filter, Show in menus). From
 * Android 13 the games' shader runs on the graphics chip each time a screen is drawn; an older
 * Android lays the lines and the phosphor over the screen. A game's own screen is left out: its
 * core draws the filter there.
 */
object CrtMenus {
    private const val KEY = "reader_crt_in_menus"

    /** Each screen's content, and whether its glass bends (its touches are then brought back: [straighten]). */
    private val screens = WeakHashMap<View, Boolean>()

    /** What the screens are drawn with (CrtLayers), read when they are shown again. */
    private var values = ""

    /** Where the CRT page shows its preview, filtered already: left as it is, the glass flat meanwhile. */
    private var clear: RectF? = null
    private var on = false
    private var bend = floatArrayOf(0f, 0f)
    private var text: String? = null
    private var broken = false

    fun wanted(context: Context): Boolean = ReaderSettings.fresh(context).getBoolean(KEY, false)

    fun setWanted(context: Context, wanted: Boolean) {
        ReaderSettings.fresh(context).edit().putBoolean(KEY, wanted).commit()
    }

    /** Follows every screen of this process but the game's. */
    fun install(app: Application) {
        app.registerActivityLifecycleCallbacks(object : Application.ActivityLifecycleCallbacks {
            override fun onActivityResumed(activity: Activity) {
                if (activity is GameActivity) return
                dress(activity.findViewById(android.R.id.content), activity is HomeActivity)
                refresh(activity)
            }

            override fun onActivityCreated(activity: Activity, state: Bundle?) = Unit
            override fun onActivityStarted(activity: Activity) = Unit
            override fun onActivityPaused(activity: Activity) = Unit
            override fun onActivityStopped(activity: Activity) = Unit
            override fun onActivitySaveInstanceState(activity: Activity, state: Bundle) = Unit
            override fun onActivityDestroyed(activity: Activity) = Unit
        })
    }

    /** Takes a screen's content in. Main thread. */
    fun dress(view: View?, bends: Boolean) {
        if (view == null || screens.put(view, bends) != null) return
        view.addOnLayoutChangeListener { _, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom ->
            if (right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop) show(view)
        }
        show(view)
    }

    /** Reads the settings again and shows them on every screen. Main thread. */
    fun refresh(context: Context) {
        val before = on
        on = wanted(context) && !broken
        if (!on && !before) return
        if (on) {
            GameNative.ensureLoaded()
            // All consoles' values, whatever the game behind the screen has.
            values = CrtLayers.values(context)
            bend = CrtNative.curve(values, true)
            on = CrtLayers.isOn(values)
        }
        for (view in screens.keys.toList()) show(view)
    }

    /** The CRT page's preview, in the window's pixels, or null once the page is closed. Main thread. */
    fun setClear(area: RectF?) {
        clear = area
        if (on) for ((view, bends) in screens.entries.toList()) if (bends) show(view)
    }

    /** A touch brought back to the place that is seen there through the bent glass. */
    fun straighten(event: MotionEvent, view: View) {
        if (!on || clear != null || view.width <= 0 || view.height <= 0 || Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) return
        val at = IntArray(2)
        view.getLocationInWindow(at)
        val point = floatArrayOf((event.x - at[0]) / view.width, (event.y - at[1]) / view.height)
        CrtSettings.fromScreen(point, bend)
        event.offsetLocation(
            at[0] + point[0].coerceIn(0f, 1f) * (view.width - 1) - event.x,
            at[1] + point[1].coerceIn(0f, 1f) * (view.height - 1) - event.y
        )
    }

    private fun show(view: View) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            try {
                view.setRenderEffect(if (on && view.width > 0 && view.height > 0) effect(view) else null)
                return
            } catch (e: IllegalArgumentException) {
                // A chip's driver that does not take the shader: the menus go without.
                Log.w("Furoshiki", "CRT filter in menus: ${e.message}")
                broken = true
                on = false
                view.setRenderEffect(null)
                return
            }
        }
        view.overlay.clear()
        if (on && view.width > 0 && view.height > 0) {
            view.overlay.add(Lines(pack(view), clear.takeIf { screens[view] == true }).apply { setBounds(0, 0, view.width, view.height) })
        }
    }

    private fun pack(view: View) = CrtNative.pack(values, view.width, view.height, view.width, view.height, 0, true)

    @RequiresApi(Build.VERSION_CODES.TIRAMISU)
    private fun effect(view: View): RenderEffect {
        val shader = RuntimeShader(text ?: CrtShaderText.forScreens(CrtNative.shader()).also { text = it })
        val values = pack(view)
        val bends = screens[view] == true
        val free = clear.takeIf { bends }
        if (!bends || free != null) {
            // Flat, with square corners: what is tapped is where it is seen.
            values[BEND_X] = 0f
            values[BEND_Y] = 0f
            values[CORNER] = 0f
        }
        shader.setFloatUniform("u", values)
        shader.setFloatUniform("free", free?.left ?: 0f, free?.top ?: 0f, free?.right ?: 0f, free?.bottom ?: 0f)
        return RenderEffect.createRuntimeShaderEffect(shader, "content")
    }

    // Places in the eight vectors (shared/reader/core/crt_shader.glsl).
    private const val HEIGHT = 9
    private const val LINES = 10
    private const val PATTERN = 13
    private const val STRENGTH = 14
    private const val PITCH = 17
    private const val BEND_X = 18
    private const val BEND_Y = 19
    private const val CORNER = 20

    /** The lines and the phosphor alone, for an Android without shaders for its views. */
    private class Lines(values: FloatArray, private val free: RectF?) : Drawable() {
        private val paint = Paint()

        init {
            val strong = values[STRENGTH]
            val tall = (values[HEIGHT] / values[LINES].toInt().coerceAtLeast(1)).roundToInt().coerceIn(2, 12)
            val wide = values[PITCH].roundToInt().coerceIn(3, 6)
            val striped = values[PATTERN] > 0.5f
            val pixels = IntArray(wide * tall) { at ->
                val dark = if (at / wide >= tall - (tall / 3).coerceAtLeast(1)) strong * 0.45f else 0f
                val tint = if (striped) strong * 0.16f else 0f
                // The dark of a line over the colour of a stripe, as one colour.
                val alpha = 1f - (1f - dark) * (1f - tint)
                val light = if (alpha > 0f) (1f - dark) * tint / alpha else 0f
                val stripe = at % wide * 3 / wide
                fun part(which: Int) = if (stripe == which) (light * 255f).roundToInt() else 0
                Color.argb((alpha * 255f).roundToInt(), part(0), part(1), part(2))
            }
            paint.shader = BitmapShader(
                Bitmap.createBitmap(pixels, wide, tall, Bitmap.Config.ARGB_8888), Shader.TileMode.REPEAT, Shader.TileMode.REPEAT
            )
        }

        override fun draw(canvas: Canvas) {
            val save = canvas.save()
            free?.let { canvas.clipOutRect(it.left.toInt(), it.top.toInt(), it.right.toInt(), it.bottom.toInt()) }
            canvas.drawRect(bounds, paint)
            canvas.restoreToCount(save)
        }

        override fun setAlpha(alpha: Int) = Unit
        override fun setColorFilter(filter: ColorFilter?) = Unit

        @Deprecated("Deprecated in Java")
        override fun getOpacity() = PixelFormat.TRANSLUCENT
    }
}

/**
 * The games' shader (shared/reader/core/crt_shader.glsl) as Android takes one for a view: the same
 * language, without a preprocessor. Its few directives are worked out here.
 */
object CrtShaderText {
    private val NAME = Regex("[A-Za-z_][A-Za-z_0-9]*")

    fun forScreens(shared: String): String {
        // A whole screen is drawn with it many times a second: the glow reads 9 places, close
        // together, where a game's reads 25 (9 read further apart leave ghosts of the letters).
        val lighter = shared.substringBefore("\n//----\n")
            .replace("#define CRT_GN 2\n", "#define CRT_GN 1\n").replace("#define CRT_GSTEP 2.2\n", "#define CRT_GSTEP 1.5\n")
        val body = expand(lighter, mapOf("CRT_QUALITY" to "0"))
            .replace(Regex("""CRT_U\((\d)\)"""), "u[$1]")
            .replace("CRT_TEX(", "crtTex(")
        return """
            uniform shader content;
            uniform vec4 u[8];
            uniform vec4 free;
            vec4 crtTex(vec2 uv) { return vec4(content.eval(uv * u[1].zw)); }
        """.trimIndent() + "\n" + body + "\n" + """
            vec4 main(vec2 at) {
                if (at.x >= free.x && at.y >= free.y && at.x < free.z && at.y < free.w) return vec4(content.eval(at));
                vec3 c = ReaderCrt(at / u[2].xy);
                return vec4(c.x, c.y, c.z, 1.0);
            }
        """.trimIndent() + "\n"
    }

    /** [text] without comments and directives, the plain names among its #define lines written out. */
    internal fun expand(text: String, given: Map<String, String>): String {
        val names = HashMap(given)
        val taken = ArrayList<Boolean>()
        val out = StringBuilder()
        for (whole in text.lines()) {
            val line = whole.substringBefore("//").trimEnd()
            val word = line.trimStart()
            when {
                word.startsWith("#ifdef ") -> taken.add(names.containsKey(word.substring(7).trim()))
                word.startsWith("#if ") -> taken.add(holds(word.substring(4), names))
                word.startsWith("#else") -> taken[taken.size - 1] = !taken.last()
                word.startsWith("#endif") -> taken.removeAt(taken.size - 1)
                taken.contains(false) || word.isEmpty() -> Unit
                word.startsWith("#define ") -> {
                    val parts = word.substring(8).trim().split(Regex("\\s+"), 2)
                    names[parts[0]] = parts.getOrElse(1) { "" }
                }
                else -> out.append(written(line, names)).append('\n')
            }
        }
        return out.toString()
    }

    /** "NAME >= number", the one kind of condition the shader has. */
    private fun holds(condition: String, names: Map<String, String>): Boolean {
        val (name, number) = condition.split(">=").map { it.trim() }
        return (names[name]?.toInt() ?: 0) >= number.toInt()
    }

    private fun written(line: String, names: Map<String, String>): String {
        var now = line
        repeat(4) { now = NAME.replace(now) { names[it.value] ?: it.value } }
        return now
    }
}
