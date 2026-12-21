# Comparison of BMS clients

2026-12-20 JST | Desk research based on public releases

## Findings

The priority for a personal client is to use familiar beatoraja skins unchanged. LR2 and LR2oraja offer useful references for judgments and gauges, the Endless Dream family for selection and repeated practice, and BMZ Player for migration and Linux audio design.

No comparative measurements were taken on hardware. Marketing claims, anecdotes and implementation languages provide no basis here for ranking latency. The review covers major branches traced through a [community list](https://bms-community.github.io/resources/), a [user comparison](https://manbow.org/?p=582) and distribution sites. A full audit of GitHub forks is outside scope. The review distinguishes IR plugins from modified clients.

## 1. Lineage and versions reviewed

- [LR2 100201 beta3](https://www.bmsoffighters.net/lr2/index.html) is a standalone Windows client.
- [beatoraja 0.8.9](https://github.com/exch-bms2/beatoraja/releases/tag/0.8.9) serves as the upstream baseline. Distinguish the [Mocha distribution](https://mocha-repository.info/download) from the development branch.
  - [LR2oraja build42501886296](https://github.com/wcko87/lr2oraja/releases/tag/build42501886296) changes upstream judgments and gauges.
    - [LR2oraja Endless Dream v0.4.0](https://github.com/seraxis/lr2oraja-endlessdream/releases/tag/v0.4.0) expands practice and selection features. Treat [experimental releases](https://github.com/seraxis/lr2oraja-endlessdream/releases) separately.
      - [Endless Dream rian fork 1.8.0](https://github.com/rian-eimu/lr2oraja-endlessdream/releases/tag/1.8.0) also changes controls, competition rules and recovery features.
- [BMZ Player v0.5.5](https://github.com/hyrorre/bmz-player/releases/tag/v0.5.5) independently implements specifications from multiple clients and sits outside this fork tree.

Lineage indicates origins. A child may lack recent changes from its parent.

## 2. Strengths and limitations by client

### LR2

**Strengths** — LR2 provides the original environment for checking legacy charts, CSV skins and play records. Demand for its judgments, gauges, selection filters and in-game arrow controls has led later forks to reintroduce these features individually. Existing players can chase old personal bests with familiar settings and controls. [Distribution and skin documentation](https://www.bmsoffighters.net/lr2/index.html) / [Changes in the rian fork](https://github.com/rian-eimu/lr2oraja-endlessdream)

**Limitations** — Client updates stopped in 2010. The distributor warns that repeated song loading in 100201 can cause a memory leak and eventual termination. Video BGA playback and obtaining old skins pose maintenance challenges. On Linux, the Windows compatibility layer adds another variable. LR2 is unsuitable for running unmodified beatoraja Lua and JSON skins. [LR2 Guidance](https://www.bmsoffighters.net/lr2/index.html) / [User setup notes](https://note.com/comic_anthurium/n/naf2a4397fdad)

**Online services** — A [contemporary comparison](https://manbow.org/?p=582) reports that the original LR2IR closed in May 2026. The [archive](https://lr2ir.com/bbs) is read-only. The [BMS-IR compatibility beta](https://bms-ir.org/new/downloads) is a separate unofficial service. Looking up past rankings and competing with new scores now involve different services.

### Upstream beatoraja

**Strengths** — This Java/libGDX client runs on Windows, macOS and Linux. It supports BMS, PMS, bmson, LN/CN/HCN, judgment timing in milliseconds, difficulty tables, restricted courses and practice mode. Version 0.8.9 added pitch preservation during practice, editing in the selection search field, update progress, per-player tags and favorites, and direct PortAudio/ALSA output on Linux. Players can find charts, practice difficult passages and review scores in one environment. [Client specifications](https://github.com/exch-bms2/beatoraja/tree/0.8.9) / [Release notes](https://github.com/exch-bms2/beatoraja/releases/tag/0.8.9)

**Limitations** — Users must manage compatibility across the Java environment including JavaFX, skins and IR plugins. Version 0.8.9 restricted Lua access to Java, files and some OS functions, along with IR plugin access to the client. Older skins and plugins may need changes. LR2 skin imports have DXA and DDS limitations. Direct loading of ZIP and some RAR archives is experimental and disabled by default. [Compatibility notes for 0.8.9](https://github.com/exch-bms2/beatoraja/releases/tag/0.8.9) / [BMS-IR supported versions](https://bms-ir.org/new/beatoraja)

**Potential pitfall** — A skin that cannot represent a state can misreport the active setting. Older LITONE skins can display BATTLE-AS as NONE, for example. Players may start a song believing the wrong option is active. [Mocha FAQ](https://mocha-repository.info/faq)

### LR2oraja

**Strengths** — Replacing the JAR in an existing beatoraja installation lets players try LR2-style judgments and gauges. This allows comparison of judgments with minimal changes to selection and chart management. [Installation instructions](https://github.com/wcko87/lr2oraja/releases/tag/build42501886296)

**Limitations** — Only the JAR is distributed. Matching client assets and Java 17 or later are required. Migration from older environments can also require additional fonts. There is no guarantee of reproducing LR2's chart interpretation, audio, input or screen transitions. Overwriting an installation can obscure the baseline version and record origins. Duplicate the environment for comparisons.

The [author's FAQ](https://github.com/wcko87/lr2oraja) assumes no IR use, while services such as [rianIR](https://rianir.link/) advertise support. Verify connectivity for each combination of distributor, build, plugin and ruleset.

### LR2oraja Endless Dream (seraxis)

**Strengths** — The client integrates an F5/Insert menu, song downloads, GBATTLE, osu! files, rate and frequency adjustments, and Random Trainer. Version v0.4.0 added layout shifting and mirroring, filters for songs left unplayed for a long time, an option to skip confirmation, and in-game lane cover, LIFT and HIDDEN adjustments. Fewer steps between attempts help players practice specific layouts. [Feature list](https://github.com/seraxis/lr2oraja-endlessdream) / [v0.4.0](https://github.com/seraxis/lr2oraja-endlessdream/releases/tag/v0.4.0)

**Limitations** — The stable release explicitly targets 0.8.8 compatibility. JARs vary by OS. Check individually for Lua APIs and skin features introduced in 0.8.9. Account for conditions changed through the mod menu when comparing replays and records. The author reports faster difficulty table processing. The speedup on this PC remains unmeasured.

### Endless Dream (rian fork)

**Strengths** — Features include LR2-style difficulty filters, arrow controls, floating high speed, fewer excessive same-lane repetitions in Extra Note, and fixes for base-62 BMS and five-key and ten-key retries. Version 1.8.0 also accepts key release at BSS endings in CN/HCN and adds backup and repair for SQLite corruption. These changes address differences in input devices and long-term use. [Fork features](https://github.com/rian-eimu/lr2oraja-endlessdream) / [1.8.0](https://github.com/rian-eimu/lr2oraja-endlessdream/releases/tag/1.8.0)

**Limitations** — DX MODE ignores chart JUDGERANK and TOTAL. The author strongly recommends separate saves and excludes DX score submissions to services other than rianIR. This mode is a poor fit for preserving the chart author's difficulty settings. Accepted actions at BSS endings also matter in version comparisons. Automatic repair cannot guarantee recovery of every record. [DX MODE documentation](https://github.com/rian-eimu/lr2oraja-endlessdream)

### BMZ Player

**Strengths** — Version v0.5.5 offers beatoraja, LR2oraja and DX rules, simultaneous scoring under multiple rulesets, seeking in autoplay and replays, and video export from selection. Automatic selection previews, per-chart volume controls, compressed charts, editor integration and OBS support help with tasks from reviewing new songs to streaming. Supported formats include 5/7/10/14-key play, 9-key PMS, 4/6/8-key play, base-62 BMS and BMSON. [v0.5.5 specifications](https://github.com/hyrorre/bmz-player/tree/v0.5.5) / [Release notes](https://github.com/hyrorre/bmz-player/releases/tag/v0.5.5)

**Migration benefits and constraints** — BMZ imports LR2 and beatoraja scores and beatoraja replays. Separate storage by ruleset helps keep personal bests under different judgments distinct. Unregistered LR2 charts cannot be matched. Grades and courses require prior registration. Version v0.5.5 stores LR2 records under LR2oraja, so they may appear to vanish when switching rules. [Migration manual](https://github.com/hyrorre/bmz-player/blob/v0.5.5/manual/ja/03-migration.md)

**Compatibility limits** — Advertised support covers beatoraja JSON/Lua, LR2 CSV and Qwilight play skins. Users reported decimal values appearing in a custom Starseeker frame and a missing scratch in fivemania purpleMIX. A [Starseeker patch](https://github.com/hyrorre/bmz-player/releases/tag/starseeker_set_0301_bmz_patch_20261123) was later released. These reports provide retest cases. Whether the issues persist or the patch resolved them remains unverified. Some bundled skins are derivatives, so success with them alone cannot establish compatibility with originals. [User report](https://manbow.org/?p=582) / [Bundled assets](https://github.com/hyrorre/bmz-player/tree/v0.5.5)

**Other constraints** — The client is in beta. Linux requires Vulkan and the standard build includes native PipeWire. Version v0.5.5 lists 24/48-key play, 18-key PMS and Arena as incomplete. The separate LR2 ruleset in the [development README](https://github.com/hyrorre/bmz-player) is absent from the [v0.5.5 rules table](https://github.com/hyrorre/bmz-player/blob/v0.5.5/manual/ja/05-play-options.md).

## 3. Source comparison of judgments and gauges

Assume an isolated single note on a regular key in seven-key play, with judgment window adjustment at 100%. Values give the outer edge of each judgment window in milliseconds on one side of center, converted from microseconds in the code. The multiplier is the input to the judgment calculation and differs from the raw chart RANK number.

| Multiplier | Upstream PGREAT / GREAT / GOOD | LR2oraja LR2 setting PGREAT / GREAT / GOOD |
|---:|---:|---:|
|25%|5 / 15 / 37.5|8 / 24 / 40|
|50%|10 / 30 / 75|15 / 30 / 60|
|75%|15 / 45 / 112.5|18 / 40 / 100|
|100%|20 / 60 / 150|21 / 60 / 120|

The values come from SEVENKEYS and NORMAL in [upstream JudgeProperty](https://github.com/exch-bms2/beatoraja/blob/0.8.9/src/bms/player/beatoraja/play/JudgeProperty.java) and LR2 and LR2_SCALING in [LR2oraja JudgeProperty](https://github.com/wcko87/lr2oraja/blob/build42501886296/src/bms/player/beatoraja/play/JudgeProperty.java). They do not represent measurements of the original LR2 client.

At 75%, an input 17 ms from center earns GREAT upstream and PGREAT in LR2oraja. At 43 ms it earns GREAT upstream and GOOD in LR2oraja. For the same player, the distribution of timing errors can reverse which client gives the higher EX score. On dense charts, assignment to the earlier or later note also matters. Window widths alone cannot explain how repeated notes, empty hits, scratches and LN endings feel.

Upstream [GaugeProperty](https://github.com/exch-bms2/beatoraja/blob/0.8.9/src/bms/player/beatoraja/play/GaugeProperty.java) also contains LR2 definitions. The NORMAL base value for BAD is −3 by default and −4 with the LR2 setting. Standard HARD progressively reduces damage at remaining gauge thresholds of 10/20/30/40/50. The LR2 setting uses a single threshold of 30. Recovery and damage adjustments also differ. Actual changes depend on TOTAL and other factors. A gauge name alone cannot identify the judgment rules.

**Implications for records** — To interpret past results, distinguish chart ID, judgment system and version, gauge, LN interpretation, speed, layout, assists and migration source. Mark missing legacy database information as unknown. In particular, when multiple forks share score.db, the filename alone cannot establish the ruleset.

## 4. Personal validation plan (2026-12-21)

Skip comparative client benchmarks. First open the usual skin read-only in its original location and check song selection display and controls. Once gameplay works, use familiar songs to assess input feel, audio, rendering and ease of retrying. If problems arise, measure only the parts of the new client needed to isolate the cause.
