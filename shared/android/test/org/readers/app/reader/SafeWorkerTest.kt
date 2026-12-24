// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader

import java.util.concurrent.Callable
import java.util.concurrent.ExecutionException
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test

class SafeWorkerTest {
    @Test
    fun aFailedTaskDoesNotEndTheThread() {
        val worker = SafeWorker("Test")
        val names = ArrayList<Long>()
        worker.execute { names.add(Thread.currentThread().id) }
        worker.execute { throw IllegalStateException("disk full") }
        worker.execute { names.add(Thread.currentThread().id) }
        // Whoever waits for an answer still gets the failure.
        val asked = worker.submit(Callable { throw IllegalStateException("asked") })
        assertThrows(ExecutionException::class.java) { asked.get() }
        worker.shutdown()
        assertTrue(worker.awaitTermination(5, TimeUnit.SECONDS))
        assertEquals(2, names.size)
        assertEquals(names[0], names[1]) // the same thread went on
    }
}
