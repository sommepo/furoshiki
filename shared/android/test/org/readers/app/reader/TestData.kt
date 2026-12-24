// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.io.File
import org.json.JSONObject

/** Test cases that the desktop tests read too: the files of `shared/testdata`. */
object TestData {
    /**
     * The cases of `shared/testdata/<name>.json`. The folder is looked for from the folder the
     * tests run in upwards, because each app that builds these tests is at another depth.
     */
    fun read(name: String): JSONObject {
        var folder: File? = File(System.getProperty("user.dir") ?: ".").absoluteFile
        while (folder != null) {
            val file = File(folder, "shared/testdata/$name.json")
            if (file.isFile) return JSONObject(file.readText())
            folder = folder.parentFile
        }
        throw IllegalStateException("shared/testdata/$name.json was not found above ${System.getProperty("user.dir")}")
    }
}
