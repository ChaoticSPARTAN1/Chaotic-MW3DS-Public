# NPC modified stats and permanent stat damage

NPC scripts and gameplay previously disagreed: Set/Mod stat deltas and temporary attribute/skill effects were not consistently read by combat, movement, detection, resistance or persuasion formulas. Attribute/skill damage and restoration also lacked persistent NPC state.

`World::actorStat` now supplies modified NPC attributes/skills to those consumers and script queries. Fractional values stay fractional in the affected formulas. Creature synthetic combat/magic skill ratings retain their existing treatment. Permanent damage has its own optional `stat_damage` reference save field, separate from script base changes; restoration removes recorded damage without increasing the undamaged base. Timed and instant incoming magic use that state, including damage that occurred while fortified. Older saves without this field still load.

## Verification

- Native fixture: 300 checks across all eight attributes and 27 NPC skills, script queries, gameplay formulas, temporary effects, permanent damage/restore, incoming magic and save/reload pass (`build/npc-stat-effects-300-second.log`).
- Real Ajira targeted enchanted-item case: 18 expectations pass in native and Azahar, including damage, restore, fortification expiry, skill effects and saves (`goty-npc-stat-magic`). Uncapped accumulated values are checked within 0.001 for per-frame float rounding.
- Eight focused native cases pass: NPC magic, player damage cap, both Corprus cures, full catalog, script stats, creature weapons and actor magic. The additional console case fails enabling a previously disabled broom; the archived pre-change executable fails the same assertion (`build/npc-stats-console-enable-baseline.log`). That separate console defect was subsequently fixed and verified in `spec/findings/disabled-script-reference.md`.

This is focused evidence, not certification of every NPC behavior or OpenMW script/API compatibility. Physical New 3DS validation remains open.
