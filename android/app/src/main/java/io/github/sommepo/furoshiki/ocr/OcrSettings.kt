// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki.ocr

import android.content.Context
import java.io.File
import org.json.JSONObject

/** The engines a game's text is read with. */
enum class OcrEngine(val id: String) {
    /** An OCR service on another machine: Furochibi's on a home server, or the OCR helper on a computer. */
    SERVICE("service"),

    /** meikiocr on this device ([MeikiOcr]), with nothing sent anywhere. */
    DEVICE("device"),

    /** Google Lens ([GoogleLens]), asked from this device: each text area read is sent to Google. */
    LENS("lens");

    companion object {
        fun of(id: String): OcrEngine? = values().firstOrNull { it.id == id }
    }
}

/**
 * The OCR settings of the device, in a file of the app's (`files/ocr.json`) that both processes
 * read fresh: the page's writes it, a game's reads it as it starts. [engine] is "" for the
 * default, else an [OcrEngine]'s id; [address] and [token] are the service's as typed (empty:
 * the one the paired home server names, without a token). [reader] is the engine that reads on
 * the device: [VOCR] (VOCR6), [MEIKIOCR], or "" for the default ([OcrModels.chosenReader]).
 */
data class OcrSettings(val engine: String = "", val address: String = "", val token: String = "", val reader: String = "") {
    fun toJson(): String = JSONObject().put("engine", engine).put("address", address).put("token", token).put("reader", reader).toString()


    companion object {
        const val VOCR = "vocr"
        const val MEIKIOCR = "meikiocr"

        private fun file(context: Context) = File(context.filesDir, "ocr.json")

        fun parse(text: String): OcrSettings {
            val root = runCatching { JSONObject(text) }.getOrNull() ?: return OcrSettings()
            val engine = root.optString("engine").takeIf { OcrEngine.of(it) != null }.orEmpty()
            return OcrSettings(engine, clean(root.optString("address")), root.optString("token").trim(), root.optString("reader").takeIf { it == VOCR || it == MEIKIOCR }.orEmpty())
        }

        fun read(context: Context): OcrSettings = parse(runCatching { file(context).readText() }.getOrDefault(""))

        fun write(context: Context, settings: OcrSettings) {
            val next = File(file(context).path + ".new")
            next.writeText(settings.toJson())
            if (!next.renameTo(file(context))) file(context).writeText(settings.toJson())
        }

        /** An address as typed made one to ask: a scheme where none was given, no slash at its end. */
        fun clean(address: String): String {
            val trimmed = address.trim().trimEnd('/')
            if (trimmed.isEmpty()) return ""
            return if ("://" in trimmed) trimmed else "http://$trimmed"
        }

        /**
         * Selects the active OCR engine. Respects an explicit Settings choice when available
         * (falling back to on-device if no service is configured, or to the service if on-device
         * models are absent). By default, dev builds ([dev]) prefer a configured OCR service,
         * while public builds default to on-device OCR. Returns null if no engine is available.
         */
        fun choose(chosen: String, dev: Boolean, serviceKnown: Boolean, deviceAvailable: Boolean): OcrEngine? {
            val wanted = wanted(chosen, dev, serviceKnown)
            return when {
                wanted == OcrEngine.LENS -> OcrEngine.LENS
                wanted == OcrEngine.SERVICE && serviceKnown -> OcrEngine.SERVICE
                wanted == OcrEngine.DEVICE && deviceAvailable -> OcrEngine.DEVICE
                deviceAvailable -> OcrEngine.DEVICE
                serviceKnown -> OcrEngine.SERVICE
                else -> null
            }
        }

        /** The engine the setting asks for: the one chosen, else the build's default ([choose] may fall back from it). */
        fun wanted(chosen: String, dev: Boolean, serviceKnown: Boolean): OcrEngine =
            OcrEngine.of(chosen) ?: if (dev && serviceKnown) OcrEngine.SERVICE else OcrEngine.DEVICE

        /** True in dev builds; the public export strips the assignment below so this evaluates to false. */
        val dev: Boolean = run {
            var own = false
            own
        }
    }
}
