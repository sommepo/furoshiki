// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

package org.readers.app.reader.mining

import kotlin.math.abs
import kotlin.math.floor

/** Helpers for interleaved 16-bit PCM. */
object PcmTools {
    /**
     * Resamples interleaved PCM with linear interpolation. Good enough for speech taken from a
     * 32.7 kHz console mix, and cheap.
     */
    fun resample(input: ShortArray, channels: Int, fromRate: Int, toRate: Int): ShortArray {
        require(channels > 0 && fromRate > 0 && toRate > 0)
        val inFrames = input.size / channels
        if (inFrames == 0 || fromRate == toRate) return input.copyOf(inFrames * channels)
        val outFrames = (inFrames.toLong() * toRate / fromRate).toInt()
        val out = ShortArray(outFrames * channels)
        val step = fromRate.toDouble() / toRate
        for (i in 0 until outFrames) {
            val position = i * step
            val index = floor(position).toInt().coerceAtMost(inFrames - 1)
            val next = (index + 1).coerceAtMost(inFrames - 1)
            val fraction = position - index
            for (c in 0 until channels) {
                val a = input[index * channels + c].toInt()
                val b = input[next * channels + c].toInt()
                out[i * channels + c] = (a + (b - a) * fraction).toInt().toShort()
            }
        }
        return out
    }

    /**
     * Drops near-silent audio from the end, keeping [paddingFrames] after the last frame louder
     * than [threshold]. Returns an empty array when everything is silent.
     */
    fun trimTrailingSilence(
        input: ShortArray,
        channels: Int,
        threshold: Int,
        paddingFrames: Int
    ): ShortArray {
        val frames = input.size / channels
        var last = -1
        var frame = frames - 1
        while (frame >= 0 && last < 0) {
            for (c in 0 until channels) {
                if (abs(input[frame * channels + c].toInt()) > threshold) {
                    last = frame
                    break
                }
            }
            frame--
        }
        if (last < 0) return ShortArray(0)
        val keep = (last + 1 + paddingFrames).coerceAtMost(frames)
        return input.copyOf(keep * channels)
    }

    /** Options for [trimToVoice], matching the desktop's VoiceTrimOptions. */
    data class VoiceTrimOptions(
        val threshold: Int = 180,
        val leadPaddingMs: Int = 200,
        val tailPaddingMs: Int = 280,
        val anchorFrame: Int = 0,
        val trimStart: Boolean = true,
        val trimEnd: Boolean = true,
        val boundedEnd: Boolean = false,
        val singleUtterance: Boolean = true,
    )

    /**
     * The part of a clip in which something is said: speech-band (200-3400 Hz) loudness in 20 ms
     * windows with dual-threshold hysteresis so quiet opening/closing consonants are kept, lookback
     * across [VoiceTrimOptions.anchorFrame] when speech started before the line's timestamp, and
     * cutoff before long trailing gaps or end-of-clip advance clicks/bleed. The desktop's
     * PcmTools::TrimToVoice, the same sums.
     */
    fun trimToVoice(input: ShortArray, channels: Int, rate: Int, threshold: Int, paddingMs: Int): ShortArray =
        trimToVoice(
            input,
            channels,
            rate,
            VoiceTrimOptions(threshold = threshold, leadPaddingMs = paddingMs, tailPaddingMs = paddingMs)
        )

    fun trimToVoice(input: ShortArray, channels: Int, rate: Int, options: VoiceTrimOptions): ShortArray {
        if (channels <= 0 || rate <= 0) return ShortArray(0)
        val frames = input.size / channels
        val anchor = options.anchorFrame.coerceIn(0, frames)
        fun fallback(): ShortArray {
            val cushion = (rate.toLong() * 100 / 1000).toInt()
            val from = if (options.trimStart && anchor > 0) maxOf(anchor - cushion, 0) else 0
            val slice = input.copyOfRange(from * channels, frames * channels)
            return if (options.trimEnd) {
                trimTrailingSilence(slice, channels, options.threshold, (rate.toLong() * options.tailPaddingMs / 1000).toInt())
            } else {
                slice
            }
        }

        val window = maxOf(rate / 50, 1) // 20 ms
        val windows = frames / window
        if (windows < 4) return fallback()

        val hpAlpha = 1.0 / (1.0 + 2.0 * kotlin.math.PI * 200.0 / rate.toDouble())
        val lpW = 2.0 * kotlin.math.PI * 3400.0 / rate.toDouble()
        val lpAlpha = lpW / (1.0 + lpW)
        var prevX = 0.0
        var prevHp = 0.0
        var prevLp = 0.0

        val loud = DoubleArray(windows)
        val full = DoubleArray(windows)
        for (w in 0 until windows) {
            var bpSum = 0.0
            var fullSum = 0.0
            val base = w * window
            for (f in 0 until window) {
                val at = (base + f) * channels
                var mono = 0.0
                for (c in 0 until channels) {
                    val v = input[at + c].toDouble()
                    mono += v
                    fullSum += v * v
                }
                mono /= channels.toDouble()
                val hp = hpAlpha * (prevHp + mono - prevX)
                val lp = prevLp + lpAlpha * (hp - prevLp)
                prevX = mono
                prevHp = hp
                prevLp = lp
                bpSum += lp * lp
            }
            loud[w] = kotlin.math.sqrt(bpSum / window.toDouble())
            full[w] = kotlin.math.sqrt(fullSum / (window * channels).toDouble())
        }

        val peakRank = minOf(loud.size / 2, 4)
        val sorted = loud.sortedArray()
        val quiet = sorted[sorted.size / 10]
        val peak = sorted[sorted.size - 1 - peakRank]

        val fullSorted = full.sortedArray()
        val fullPeak = fullSorted[fullSorted.size - 1 - peakRank]
        val absHigh = options.threshold / 3.0
        val absLow = options.threshold / 6.0
        if (fullPeak <= absHigh) return ShortArray(0)
        if (peak <= absHigh) return fallback()
        if (peak < quiet * 1.8) return fallback()

        val highGate = maxOf(quiet * 1.8, peak * 0.06, absHigh)
        val lowGate = maxOf(quiet * 1.25, peak * 0.02, absLow)
        val confirmRun = 3
        val closureBridge = 2

        data class Island(var start: Int, var end: Int)
        val islands = ArrayList<Island>()
        fun addSeed(seedS: Int, seedE: Int) {
            var s = seedS
            var e = seedE
            var gap = 0
            for (w in s - 1 downTo 0) {
                if (loud[w] > lowGate) {
                    s = w
                    gap = 0
                } else if (++gap > closureBridge) {
                    break
                }
            }
            gap = 0
            for (w in e + 1 until windows) {
                if (loud[w] > lowGate) {
                    e = w
                    gap = 0
                } else if (++gap > closureBridge) {
                    break
                }
            }
            if (islands.isNotEmpty() && s <= islands.last().end + 1 + closureBridge) {
                islands.last().end = maxOf(islands.last().end, e)
            } else {
                islands.add(Island(s, e))
            }
        }

        var run = 0
        var seedStart = -1
        for (w in 0 until windows) {
            if (loud[w] > highGate) {
                if (++run == confirmRun) seedStart = w - confirmRun + 1
            } else {
                if (seedStart >= 0) {
                    addSeed(seedStart, w - 1)
                    seedStart = -1
                }
                run = 0
            }
        }
        if (seedStart >= 0) addSeed(seedStart, windows - 1)
        if (islands.isEmpty()) return ShortArray(0)

        val anchorW = (anchor / window).coerceIn(0, windows)
        var firstIdx = islands.size
        if (options.trimStart) {
            for (i in islands.indices) {
                if (islands[i].start <= anchorW && islands[i].end >= anchorW) {
                    firstIdx = i
                    break
                }
            }
            if (firstIdx == islands.size) {
                for (i in islands.indices) {
                    if (islands[i].start >= anchorW) {
                        firstIdx = i
                        break
                    }
                }
            }
            if (firstIdx == islands.size) return ShortArray(0)
            while (firstIdx + 1 < islands.size) {
                val cur = islands[firstIdx]
                val next = islands[firstIdx + 1]
                val curLen = cur.end - cur.start + 1
                val gap = next.start - cur.end - 1
                val nextLen = next.end - next.start + 1
                if (curLen < 8 && gap >= 20 && nextLen >= 15 && next.start - anchorW <= 150) {
                    firstIdx++
                } else {
                    break
                }
            }
        } else {
            for (i in islands.indices) {
                if (islands[i].end >= anchorW) {
                    firstIdx = i
                    break
                }
            }
            if (firstIdx == islands.size) firstIdx = 0
        }

        var lastIdx = islands.size - 1
        if (options.trimEnd) {
            if (!options.singleUtterance) {
                lastIdx = islands.size - 1
            } else {
                val maxInternalGap = 90 // 1800 ms
                val tailBleedGap = 25   // 500 ms
                val tailBleedMax = if (options.boundedEnd) 20 else 8
                lastIdx = firstIdx
                var spoken = islands[firstIdx].end - islands[firstIdx].start + 1
                for (i in firstIdx + 1 until islands.size) {
                    val gap = islands[i].start - islands[lastIdx].end - 1
                    val len = islands[i].end - islands[i].start + 1
                    val atTail = i + 1 == islands.size && islands[i].end >= windows - 5
                    if (spoken >= 12 && gap >= maxInternalGap) {
                        if (spoken < 20 && len >= spoken * 3 && !atTail) {
                            lastIdx = i
                            spoken += len
                            continue
                        }
                        break
                    }
                    if (spoken >= 12 && atTail && gap >= tailBleedGap && len <= tailBleedMax) {
                        break
                    }
                    lastIdx = i
                    spoken += len
                }
            }
        }

        val leadPad = (rate.toLong() * options.leadPaddingMs / 1000).toInt()
        val tailPad = (rate.toLong() * options.tailPaddingMs / 1000).toInt()
        var begin = 0
        if (options.trimStart) {
            begin = maxOf(islands[firstIdx].start * window - leadPad, 0)
            if (firstIdx > 0) {
                val prevEnd = (islands[firstIdx - 1].end + 1) * window
                begin = maxOf(begin, prevEnd)
            }
        }
        var end = frames
        if (options.trimEnd) {
            end = minOf((islands[lastIdx].end + 1) * window + tailPad, frames)
            if (lastIdx + 1 < islands.size) {
                val nextStart = islands[lastIdx + 1].start * window
                end = minOf(end, nextStart)
            }
        }
        if (begin >= end) return ShortArray(0)
        return input.copyOfRange(begin * channels, end * channels)
    }

    /** Fades the first and last [frames] frames to avoid clicks at the clip edges. */
    fun fadeEdges(samples: ShortArray, channels: Int, frames: Int) {
        val total = samples.size / channels
        val n = frames.coerceAtMost(total / 2)
        for (i in 0 until n) {
            val gain = i.toFloat() / n
            for (c in 0 until channels) {
                val head = i * channels + c
                val tail = (total - 1 - i) * channels + c
                samples[head] = (samples[head] * gain).toInt().toShort()
                samples[tail] = (samples[tail] * gain).toInt().toShort()
            }
        }
    }
}
