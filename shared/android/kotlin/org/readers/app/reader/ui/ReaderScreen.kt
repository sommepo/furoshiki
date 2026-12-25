// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.ui

import android.os.Bundle
import android.util.TypedValue
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.updatePadding
import com.google.android.material.appbar.MaterialToolbar
import com.google.android.material.color.MaterialColors
import org.readers.app.R

/**
 * Base for the reader's own screens (statistics, dictionaries, Anki setup, backlog, settings):
 * the app theme, a toolbar with a back arrow and a content area kept clear of the system bars.
 */
abstract class ReaderScreen : AppCompatActivity() {
    protected lateinit var toolbar: MaterialToolbar
        private set

    /** Root below the toolbar; subclasses add their content here. */
    protected lateinit var content: LinearLayout
        private set

    protected abstract val titleRes: Int

    /** A screen opened from one that shows the page's places shows them too. */
    @Deprecated("Deprecated in Java")
    @Suppress("DEPRECATION")
    override fun startActivityForResult(intent: android.content.Intent, requestCode: Int, options: Bundle?) {
        if (this.intent.getBooleanExtra(EXTRA_FROM_PAGE, false) && intent.component?.packageName == packageName) intent.putExtra(EXTRA_FROM_PAGE, true)
        super.startActivityForResult(intent, requestCode, options)
    }

    private val openDialogs = ArrayList<android.app.Dialog>()
    private val openSheets = ArrayList<ReaderSheet>()

    /** Shows [dialog] and dismisses it in [onDestroy] so a closing screen never leaks a window. */
    protected fun <T : android.app.Dialog> showDialog(dialog: T): T {
        if (isFinishing || isDestroyed) return dialog
        openDialogs.add(dialog)
        dialog.setOnDismissListener { openDialogs.remove(dialog) }
        // Opened whole: on its side a screen is so low that a sheet's first position shows little of it.
        (dialog as? com.google.android.material.bottomsheet.BottomSheetDialog)?.behavior?.apply {
            skipCollapsed = true
            state = com.google.android.material.bottomsheet.BottomSheetBehavior.STATE_EXPANDED
        }
        dialog.show()
        return dialog
    }

    protected fun showDialog(builder: SheetBuilder): ReaderSheet = showSheet(builder.create())

    /** Shows [sheet], resizes it on configuration changes and dismisses it in [onDestroy]. */
    protected fun showSheet(sheet: ReaderSheet): ReaderSheet {
        if (isFinishing || isDestroyed) return sheet
        openSheets.add(sheet)
        val previous = sheet.onDismiss
        sheet.onDismiss = {
            openSheets.remove(sheet)
            previous?.invoke()
        }
        sheet.show()
        return sheet
    }

    override fun onConfigurationChanged(newConfig: android.content.res.Configuration) {
        super.onConfigurationChanged(newConfig)
        openSheets.toList().forEach { it.resize() }
        content.requestLayout()
    }

    override fun onDestroy() {
        openDialogs.toList().forEach { runCatching { if (it.isShowing) it.dismiss() } }
        openDialogs.clear()
        openSheets.toList().forEach { runCatching { it.dismiss() } }
        openSheets.clear()
        super.onDestroy()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        // The console's theme for the reader's pages (ConsoleLook).
        ConsoleLook.theme(this)
        super.onCreate(savedInstanceState)

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(MaterialColors.getColor(this, com.google.android.material.R.attr.colorSurface))
        }
        toolbar = MaterialToolbar(this).apply {
            setTitle(titleRes)
            setNavigationIcon(R.drawable.ic_reader_x_back)
            setNavigationContentDescription(R.string.reader_back)
            setNavigationOnClickListener { onBackPressedDispatcher.onBackPressed() }
        }
        root.addView(toolbar, LinearLayout.LayoutParams(MATCH, WRAP))
        content = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        root.addView(content, LinearLayout.LayoutParams(MATCH, 0, 1f))
        // The console's own dressing of the page, where it has one (ConsoleLook).
        ConsoleLook.dressScreen(this, root, toolbar) { onBackPressedDispatcher.onBackPressed() }
        setContentView(root)

        ViewCompat.setOnApplyWindowInsetsListener(root) { view, insets ->
            val bars = insets.getInsets(
                WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout() or
                    WindowInsetsCompat.Type.ime()
            )
            view.updatePadding(left = bars.left, top = bars.top, right = bars.right, bottom = bars.bottom)
            insets
        }
    }

    protected fun dp(value: Float): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics).toInt()

    /** A vertically scrolling column with standard padding, added to [content]. */
    protected fun scrollingColumn(): LinearLayout {
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16f), dp(8f), dp(16f), dp(24f))
        }
        val scroll = ScrollView(this)
        scroll.addView(column, ViewGroup.LayoutParams(MATCH, WRAP))
        content.addView(scroll, LinearLayout.LayoutParams(MATCH, MATCH))
        return column
    }

    protected fun heading(text: CharSequence) = TextView(this).apply {
        this.text = text
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
        setTextColor(MaterialColors.getColor(this, com.google.android.material.R.attr.colorPrimary))
        setPadding(0, dp(18f), 0, dp(6f))
    }

    protected fun body(text: CharSequence, sizeSp: Float = 15f) = TextView(this).apply {
        this.text = text
        setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp)
        setTextColor(MaterialColors.getColor(this, com.google.android.material.R.attr.colorOnSurface))
        setLineSpacing(0f, 1.15f)
    }

    protected fun note(text: CharSequence) = body(text, 13f).apply {
        setTextColor(MaterialColors.getColor(this, com.google.android.material.R.attr.colorOnSurfaceVariant))
    }

    protected fun spacer(heightDp: Float) = View(this).apply {
        layoutParams = LinearLayout.LayoutParams(MATCH, dp(heightDp))
    }

    companion object {
        /** The screen was opened from the app's home page. */
        const val EXTRA_FROM_PAGE = "from_page"

        const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
        const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT
    }
}
