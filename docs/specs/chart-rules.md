# Chart scoring metadata

[Issue #34](https://github.com/izu-san/septone/issues/34) prepares seven-key ordinary LN rules for #35. Resolve once per Chart from the bytes and active branch used for notes, in preparation and playback decoding. Keep the winning raw rank with its directive kind, raw TOTAL and effective rank percent and gauge total. Missing fields stay absent in raw metadata. Placement only moves notes. See [live chart rules](live-chart-rules.md) for the session and history integration.

## Reference

Use beatoraja 0.8.9 (83574048ba489082eb46df7fe9806b464bf1f526), lib/jbms-parser.jar (BMSDecoder, BMSONDecoder, BMSModel and BMSModelUtils), then play/BMSPlayerRule.validate and JudgeProperty NORMAL. JudgeManager uses the resolved percentage for windows and GrooveGauge uses the resolved total for gauge changes. For ordinary LN count each playable head once including scratch, excluding tails, extra layers, invisible notes and BGM. CN and HCN semantics remain outside this chart subset.

- Text BMS uses the last valid active declaration across RANK and DEFEXRANK, and independently the last valid TOTAL. Accept signed decimal int32 ranks and finite decimal totals including exponent notation. Ignore malformed or out-of-domain declarations like the loader warnings. An active LNMODE 0 resets to the ordinary LN default. No Java hex floats or suffixes. RANK 0 through 4 maps to 25, 50, 75, 100, 125 percent. Missing rank means index 2. Positive DEFEXRANK scales 75 by that percentage with integer truncation (101 gives 75, 80 gives 60). Reject a winning value above INT_MAX / 75 instead of emulating Java overflow. Only positive TOTAL is absolute.
- bmson info.judge_rank is a signed int32, absent means 100, negative gives 75, 0 through 4 use the index table and 5 or more are direct percentages. info.total is a finite number. Absent or nonpositive means use the default. Otherwise divide by 100 then multiply by the default. Reject wrong types including explicit null instead of Java coercion.
- For N heads the default total is max(260, 7.605 × N / (0.01 × N + 6.5)). For two heads, missing BMS TOTAL gives 260 and bmson total 50 gives 130.
- Reject nonfinite or underflowed effective totals. Keep representable reference values outside the #6 scorer limits for inspection, with an explicit compatibility query shared with the scorer (rank 25..125 and total in (0, 1000000]). For example DEFEXRANK 1 resolves to 0 and bmson rank 5 to 5. Neither is scorable. Never clamp. The timeline checks compatibility before play.

Check paired inputs, overrides, boundaries, malformed inputs, note counting above the default floor and retry placement. Compare decoded note count, rank and total with the pinned parser and rule validation on local charts of both formats.

## Preparation boundaries

Use the existing text reader (initial UTF-8 BOM, case-insensitive exact command, space/tab separators and trimmed arguments). Accept ASCII digits with optional single sign and leading zeros. Non-ASCII digits, nonfinite or unrepresentable text numbers and Java-only forms count as malformed. Fail preparation on a final DEFEXRANK multiplication overflow. Keep binary64 operation order as written without contraction. Positive subnormals are allowed, a computed zero fails. For bmson follow the strict JSON policy in [bmson](bmson.md), including required info object, no duplicate fields, no fractional or exponent tokens for integer fields and no numeric overflow.

Fix unspecified holds to ordinary LN. Exclude mines. Fail preparation on BMS holds with active LNMODE 2 or 3 and bmson holds with effective type 2 or 3 (note t overrides info.ln_type for 1..3). This prevents counting CN or HCN heads as ordinary LN. Keep the current scorer range because #6 verified only that range and uses bounded integer window arithmetic and a fixed search horizon. Higher and lower reference rates require separate window verification before live use.

Reproduce the comparison with Java 21, the pinned jar, JudgeProperty and BMSPlayerRule (only GaugeProperty enum names are needed). For each nonrandom seven-key file use ChartDecoder.getDecoder(path).decode(path), call BMSPlayerRule.validate once, then compare getTotalNotes(), getJudgerank() and getTotal() to Chart notes and rules. Keep private results aggregate. Unit tests use self-authored inputs and fixed reference values.

## Known differences from the reference

The Java loader can accept Unicode digits for ranks and Java numeric forms such as 2f, 0x1p4 and Infinity for TOTAL. Septone ignores those rank and total declarations under the ASCII and finite decimal policy above. For charts with holds, any malformed active LNMODE declaration instead fails preparation to avoid silently treating charge notes as ordinary LN. Only read bmson ln_type for holds without a valid per-note type. The strict integer policy also applies to these consumed type fields.
