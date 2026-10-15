# Storage Home teleport cups and Master Index verification

The original Storage Home cups are scripted MISC items. Dragging one from the inventory bag into the player equipment box must trigger its OnPCEquip local. The UI previously allowed that gesture only for ordinary wearable/equipment categories; the scripts existed but the player could not activate the cups through that gesture.

Scripted miscellaneous items declaring OnPCEquip now support that drag, inventory activation and quick keys. They trigger without taking a worn slot, so repeated use works. Ordinary miscellaneous clutter does not gain an action. The nine-choice world teleport menu uses compact buttons so Cancel Teleport remains visible and touchable.

`goty-storage-home-teleports` performs actual touch drags for both cups. It checks the home, all eight world destinations (Vivec, Ald'ruhn, Balmora, Sadrith Mora, Gnisis, Dagon Fel, Vos and Molag Mar), every home return, touch cancellation, and use after save/load: 19/19 expectations pass natively and in Azahar, with zero driver failures, monitor warnings, load errors or save errors. The final case closes inventory and allows four unpaused world seconds at each arrival. An earlier menu-only rapid loop met every functional assertion but tripped the cell streaming monitor, whose clock stops in menus; that stress observation is retained in the build logs.

`goty-master-index` now checks all ten Folms Mirel destinations and both return propylons in each chamber after the real index turn-in dialogue. Native: 55/55 expectations including saved Master Index and journal state. The initial Hlormaren outward/return route and quest turn-ins also pass in Azahar (15 expectations).

Levitation: `goty-levitation-interventions` passes 27 expectations natively and in Azahar, including actual ascent, effect expiry, interventions and save/reload. Native water ascent and indoor collision cases also pass.

Ten focused native regressions pass, including touch equipment, worn scrolling, quick keys, NPC stat magic, the full catalog and both Corprus cases. Physical New 3DS verification remains open.
