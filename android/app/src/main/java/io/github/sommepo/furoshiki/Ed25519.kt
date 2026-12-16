// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

package io.github.sommepo.furoshiki

import java.math.BigInteger
import java.security.MessageDigest

/**
 * Self-contained RFC 8032 Ed25519 signature verification over GF(2^255-19) using BigInteger and
 * SHA-512 so it runs identically on Android API 29+ and JVM tests without external crypto packages.
 */
object Ed25519 {
    /** Embedded Ed25519 public key (64 hex chars, 32 bytes) for the public cores-index branch. */
    const val PUBLIC_KEY_HEX = "77ddbe8da743553fd1159beb44d71a7411d25d8c6ca0ba58a16821bedd223031"

    private val P = BigInteger.ONE.shiftLeft(255).subtract(BigInteger.valueOf(19))
    private val L = BigInteger.ONE.shiftLeft(252)
        .add(BigInteger("27742317777372353535851937790883648493"))
    private val D = BigInteger.valueOf(-121665)
        .multiply(BigInteger.valueOf(121666).modInverse(P)).mod(P)
    private val D2 = D.shiftLeft(1).mod(P)
    private val I = BigInteger.valueOf(2).modPow(P.subtract(BigInteger.ONE).shiftRight(2), P)
    private val EXP = P.add(BigInteger.valueOf(3)).shiftRight(3)
    private val BY = BigInteger.valueOf(4).multiply(BigInteger.valueOf(5).modInverse(P)).mod(P)
    private val BX = recoverX(BY, false)!!
    private val BASE = Point(BX, BY, BigInteger.ONE, BX.multiply(BY).mod(P))
    private val IDENTITY = Point(BigInteger.ZERO, BigInteger.ONE, BigInteger.ONE, BigInteger.ZERO)

    private data class Point(val x: BigInteger, val y: BigInteger, val z: BigInteger, val t: BigInteger)

    private fun recoverX(y: BigInteger, sign: Boolean): BigInteger? {
        if (y >= P) return null
        val y2 = y.multiply(y).mod(P)
        val u = y2.subtract(BigInteger.ONE).mod(P)
        val v = D.multiply(y2).add(BigInteger.ONE).mod(P)
        val x2 = u.multiply(v.modInverse(P)).mod(P)
        var x = x2.modPow(EXP, P)
        if (x.multiply(x).mod(P) != x2) {
            x = x.multiply(I).mod(P)
            if (x.multiply(x).mod(P) != x2) return null
        }
        if (x.signum() == 0 && sign) return null
        if (x.testBit(0) != sign) x = P.subtract(x).mod(P)
        return x
    }

    private fun decodePoint(bytes: ByteArray): Point? {
        if (bytes.size != 32) return null
        val sign = (bytes[31].toInt() and 0x80) != 0
        val copy = bytes.copyOf()
        copy[31] = (copy[31].toInt() and 0x7f).toByte()
        val y = littleEndian(copy)
        val x = recoverX(y, sign) ?: return null
        return Point(x, y, BigInteger.ONE, x.multiply(y).mod(P))
    }

    private fun encodePoint(p: Point): ByteArray {
        val zi = p.z.modInverse(P)
        val x = p.x.multiply(zi).mod(P)
        val y = p.y.multiply(zi).mod(P)
        val out = ByteArray(32)
        val be = y.toByteArray()
        for (i in be.indices) {
            val pos = be.size - 1 - i
            if (i < 32) out[i] = be[pos]
        }
        if (x.testBit(0)) out[31] = (out[31].toInt() or 0x80).toByte()
        return out
    }

    private fun add(p: Point, q: Point): Point {
        val a = p.y.subtract(p.x).multiply(q.y.subtract(q.x)).mod(P)
        val b = p.y.add(p.x).multiply(q.y.add(q.x)).mod(P)
        val c = p.t.multiply(q.t).multiply(D2).mod(P)
        val d = p.z.multiply(q.z).shiftLeft(1).mod(P)
        val e = b.subtract(a).mod(P)
        val f = d.subtract(c).mod(P)
        val g = d.add(c).mod(P)
        val h = b.add(a).mod(P)
        return Point(
            e.multiply(f).mod(P),
            g.multiply(h).mod(P),
            f.multiply(g).mod(P),
            e.multiply(h).mod(P),
        )
    }

    private fun mul(p: Point, scalar: BigInteger): Point {
        var r = IDENTITY
        var cur = p
        var k = scalar
        while (k.signum() > 0) {
            if (k.testBit(0)) r = add(r, cur)
            cur = add(cur, cur)
            k = k.shiftRight(1)
        }
        return r
    }

    private fun littleEndian(bytes: ByteArray): BigInteger {
        val rev = ByteArray(bytes.size)
        for (i in bytes.indices) rev[i] = bytes[bytes.size - 1 - i]
        return BigInteger(1, rev)
    }

    private fun decodeHex(hex: String, expectedBytes: Int): ByteArray? {
        val s = hex.trim()
        if (s.length != expectedBytes * 2) return null
        // ASCII hex only: Character.digit also takes the digits of other scripts.
        fun nibble(c: Char): Int = when (c) {
            in '0'..'9' -> c - '0'
            in 'a'..'f' -> c - 'a' + 10
            in 'A'..'F' -> c - 'A' + 10
            else -> -1
        }
        val out = ByteArray(expectedBytes)
        for (i in 0 until expectedBytes) {
            val hi = nibble(s[i * 2])
            val lo = nibble(s[i * 2 + 1])
            if (hi < 0 || lo < 0) return null
            out[i] = ((hi shl 4) or lo).toByte()
        }
        return out
    }

    fun verify(message: ByteArray, signature: ByteArray, publicKey: ByteArray): Boolean {
        if (signature.size != 64 || publicKey.size != 32) return false
        val rBytes = signature.copyOfRange(0, 32)
        val s = littleEndian(signature.copyOfRange(32, 64))
        if (s >= L) return false
        val a = decodePoint(publicKey) ?: return false
        val rPoint = decodePoint(rBytes) ?: return false
        val digest = MessageDigest.getInstance("SHA-512").apply {
            update(rBytes)
            update(publicKey)
            update(message)
        }.digest()
        val k = littleEndian(digest).mod(L)
        val lhs = mul(BASE, s)
        val rhs = add(rPoint, mul(a, k))
        return encodePoint(lhs).contentEquals(encodePoint(rhs))
    }

    fun verifyHex(message: ByteArray, signatureHex: String, publicKeyHex: String = PUBLIC_KEY_HEX): Boolean {
        val sig = decodeHex(signatureHex, 64) ?: return false
        val pub = decodeHex(publicKeyHex, 32) ?: return false
        return verify(message, sig, pub)
    }
}
