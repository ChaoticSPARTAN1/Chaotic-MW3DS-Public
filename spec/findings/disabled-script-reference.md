# Named script targets remain addressable after Disable

The Census and Excise Office contains two instances of `misc_com_broom_01`. Named lookup preferred a visible instance, so disabling the first broom made a later Enable command address the second. Searching unloaded cells could also prefer a visible duplicate over a disabled active instance.

Named script lookup now includes disabled, unpicked, selected-profile instances in its active-cell search. Visibility-based gameplay searches keep their existing behavior. This matches OpenMW's active-cell-first `World::searchPtr` and `CellStore::getPtr`/search behavior: disabled references remain addressable. The implementation is independent port code.

References: [OpenMW world lookup](https://github.com/OpenMW/openmw/blob/master/apps/openmw/mwworld/worldimp.cpp), [OpenMW cell lookup](https://github.com/OpenMW/openmw/blob/master/apps/openmw/mwworld/cellstore.cpp).

`goty-console-mwscript` passes 8/8 expectations natively and in Azahar. It exercises actual typed console commands with two same-ID brooms, repeated Disable/Enable and a disabled-reference save/reload. The archived pre-change executable fails the original re-enable assertion. Native regression results are 11/12 strict cases; `hw-scriptplace` meets its seven assertions but retains the same lookout navigation warp and streaming warning on the archived pre-change executable. That separate issue remains open.

Evidence: `build/console-disabled-reference-native.log`, `build/disabled-reference-console-azahar.log`, `build/disabled-reference-regressions.log`, `build/disabled-ref-placement-baseline.log`. Physical 3DS validation remains open.
