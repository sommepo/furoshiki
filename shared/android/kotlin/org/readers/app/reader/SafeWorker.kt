// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit

/**
 * One thread that does its tasks in order. A task given with [execute] that fails (a full disk, a
 * database that is locked) is logged and the next one goes on: an exception that leaves the
 * thread would end the app, and the game with it. What is given with submit still throws to
 * whoever waits for it.
 */
class SafeWorker(name: String) : ThreadPoolExecutor(1, 1, 0L, TimeUnit.MILLISECONDS, LinkedBlockingQueue(), { Thread(it, name) }) {
    override fun execute(command: Runnable) = super.execute {
        try {
            command.run()
        } catch (e: Exception) {
            ReaderLog.error("[Reader] A task failed: $e")
        }
    }
}
