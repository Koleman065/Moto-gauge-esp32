package com.motogauge

/**
 * Best-effort parser for Google Maps' ongoing navigation notification.
 * Google doesn't document this format and it varies by version, so this is a
 * heuristic starting point. Use the debug log in the app to see the real fields
 * on your phone, then tune the rules below.
 *
 * Arrow ids match arrow_id_t in the firmware (protocol.h).
 */
object MapsParser {
    data class Nav(
        val arrow: Int, val dist: String, val maneuver: String,
        val street: String, val eta: String, val remaining: String,
    )

    private val PURE_DIST = Regex("""^\s*\d+(?:[.,]\d+)?\s?(?:mi|km|m|ft|yd)\s*$""", RegexOption.IGNORE_CASE)
    private val ANY_DIST = Regex("""\d+(?:[.,]\d+)?\s?(?:mi|km|m|ft|yd)\b""", RegexOption.IGNORE_CASE)
    private val TIME_OF_DAY = Regex("""\d{1,2}:\d{2}\s?(?:[AaPp][Mm])?""")
    private val DURATION = Regex("""^\d+\s?(?:min|mins|h|hr|hrs)\b.*""", RegexOption.IGNORE_CASE)
    private val SPLIT = Regex("""\s*[\u00B7\u2022|\n]\s*""")
    private val ONTO = Regex("""^(.+?)\s+((?:onto|on|toward|towards|at)\s+.+)$""", RegexOption.IGNORE_CASE)

    /**
     * @param extraTexts distance/street candidates (live-update primary/secondary info, text, bigText)
     * @param title      full instruction, e.g. "Head toward 18th St" or "Turn left onto Main St"
     * @param subText    e.g. "Arrive 11:13"
     */
    fun parse(extraTexts: List<String?>, title: String?, subText: String?): Nav? {
        val tokens = extraTexts.filterNotNull()
            .flatMap { it.split(SPLIT) }
            .map { it.trim() }
            .filter { it.isNotEmpty() }
            .distinct()

        val dist = tokens.firstOrNull { PURE_DIST.matches(it) } ?: ""
        val fallback = tokens.firstOrNull {
            !PURE_DIST.matches(it) && !DURATION.matches(it) && !TIME_OF_DAY.containsMatchIn(it)
        } ?: ""

        val t = title?.trim().orEmpty()
        val instruction = if (t.isNotEmpty()) t else fallback
        if (dist.isEmpty() && instruction.isEmpty()) return null

        // "Turn left onto Main St" -> maneuver "Turn left", street "onto Main St"
        var maneuver = instruction
        var street = ""
        ONTO.find(instruction)?.let { m ->
            maneuver = m.groupValues[1]
            street = m.groupValues[2]
        }

        val sub = subText ?: ""
        val eta = TIME_OF_DAY.find(sub)?.value?.trim() ?: ""
        val rem = ANY_DIST.find(sub)?.value ?: ""

        // e.g. title "Arriving", text "at Home": keep the second line as the street
        if (street.isEmpty() && fallback.isNotEmpty() && fallback != instruction) street = fallback

        return Nav(arrowFor(instruction), dist, maneuver, street, eta, rem)
    }

    /** Keyword-based arrow choice. Ids: 1 straight, 2 left, 3 right, 4/5 slight L/R,
     *  6/7 sharp L/R, 8 u-turn, 9 roundabout, 10 arrive. */
    fun arrowFor(text: String): Int {
        val t = text.lowercase()
        return when {
            "reroute" in t || "rerouting" in t || "starting" in t -> 0
            "u-turn" in t || "u turn" in t -> 8
            "roundabout" in t || "rotary" in t -> 9
            "arriv" in t || "destination" in t -> 10
            "sharp left" in t -> 6
            "sharp right" in t -> 7
            "slight left" in t || "bear left" in t || "keep left" in t -> 4
            "slight right" in t || "bear right" in t || "keep right" in t -> 5
            "left" in t -> 2
            "right" in t -> 3
            else -> 1
        }
    }
}
