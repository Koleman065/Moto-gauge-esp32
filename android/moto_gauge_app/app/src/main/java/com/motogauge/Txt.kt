package com.motogauge

import java.text.Normalizer

/** Text helpers: the gauge font only has plain ASCII, so everything is sanitised first. */
object Txt {
    fun ascii(s: String?): String {
        if (s == null) return ""
        val n = Normalizer.normalize(s, Normalizer.Form.NFD)
        val sb = StringBuilder()
        for (ch in n) {
            when {
                ch.code in 32..126 -> sb.append(ch)
                ch == '\u00B7' || ch == '\u2022' -> sb.append('-')
                ch == '\u2013' || ch == '\u2014' -> sb.append('-')
                ch == '\u2018' || ch == '\u2019' -> sb.append('\'')
                ch == '\u201C' || ch == '\u201D' -> sb.append('"')
                else -> { /* drop accents and unsupported glyphs */ }
            }
        }
        return sb.toString().trim()
    }

    fun clip(s: String, max: Int): String = if (s.length <= max) s else s.substring(0, max).trim()
}
