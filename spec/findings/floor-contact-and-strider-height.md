# Floor contact, streamed support and the Aldruhn strider approach

## Small overlap with a returning floor

The wandering Vivec ordinator repeatedly appeared at `(35178, -90483, -95)`, 33 units below support at approximately -62.16. Actor gravity queried floors up to 40 units above the feet, but its standing branch only corrected downward. Returning streamed geometry could therefore leave a stationary actor inside that small overlap until another movement step corrected it.

The standing branch now resolves an upward overlap of at most 40 units as well as settling downward. Larger upward moves are explicitly excluded, including a higher water surface. Falling time, acceleration, landing and damage remain active.

`goty-npc-floor-overlap` reproduces the saved bad position with the real console using a uniquely identified stationary NPC at that exact location. All nine checks pass in native and on the program extracted from the actual private CIA in Azahar. It resolves -95 to -62.16, then separately drops the NPC from Z 500: the NPC is still at Z 480.49 early in the fall, lands at -62.16, and loses approximately 4.99 health. The archived executable fails the overlap-height check and emits the original 33-unit monitor while passing the ordinary fall checks. Logs: `build/npc-floor-overlap-fall.log`, `build/npc-floor-overlap-final-baseline.log`, and `build/floor-contact-goty-npc-floor-overlap-azahar.log`.

## Waiting for neighboring support geometry

Danso Indules's apparent 1886-unit gap happened while his own cell was loaded but the neighboring cell containing his support was not. The existing physics guard deliberately held him steady instead of dropping him onto a distant lower surface. The monitor checked only his position's cell and incorrectly treated that actual hold as idle unsupported placement.

Gravity now records its existing hold in a transient `waitingForFloor` flag. The monitor waits during that actual physics state. When the next support query succeeds, the flag clears and normal floor checks resume. No new fall exemption or cell-specific rule is added to physics. `goty-danso-floor-streaming` replays the original Omani Manor flight from the connected character, checks Danso stays alive at his platform height, loads the neighboring support, and verifies normal contact within eight units. Six checks pass natively and in Azahar. The archived executable passes all six position/health checks but emits the original erroneous floor monitor. See `build/danso-floor-after.log`, `build/danso-floor-final-baseline.log`, and `build/floor-contact-goty-danso-floor-streaming-azahar.log`.

## Authored strider platform height

Two main-route walks requested `(-17550, 54770, 2400)`, below the actual upper platform. Navam Veran's authored position is approximately `(-17654.55, 54770.06, 2774.66)`; nearby grid points put the ramp top at 2688 and the deck at 2775. The incorrect height selected the lower route, then rejected its endpoint as too far from the requested spot. A direct walk and boosted stuck jumps followed.

Both main-route targets now use Z 2775 at the same XY coordinates. `goty-aldruhn-intervention-descent` loads the same character, uses the authored Almsivi Intervention, walks the town/ramp route to the deck, activates Navam and travels to Gnisis under LEGIT navigation. It passes without a fall or navigation warp on both the archived and final native programs; the corrected target yields 23 route points and a 9.6-second native walk. Azahar also passes without warnings, errors or warps. This is a test-route coordinate correction. The trial change to slow all straight descents was removed; player physics and driver movement code are unchanged.

## Scope of verification

Ten focused native AI, floor, magic and navigation cases pass with strict navigation (`build/native-results/20261015-004933`). The floor case was then expanded to nine assertions, including the normal fall above, and rerun separately. The final connected prison-ship main route meets **193/193** story/item checks with zero driver failures, monitor warnings, load errors or save errors: `build/floor-contact-full-main.log`. The run uses the existing test boosts and scripted travel, so it does not establish an unassisted playthrough.

The new private CIA's exact NCCH program passes the three focused Azahar cases above (9, 6 and 1 checks) against the compatible SD profile. A full modular-pack Azahar run fails before its first journey at step 21 during reference parsing. A separate GDB replay confirms the main thread in `outOfMemory`, called by `std::vector<Ref>` growth to 256 entries inside `parseRefs`, while starting an optional neighboring cell. The full emulator, full GOTY, Lua/mod and physical-device gates remain open. Diagnostic evidence: `build/floor-contact-modular-full-main-azahar-stall-game.log`, `build/floor-contact-modular-debug-stall-game.log`, `build/floor-contact-modular-gdb.txt`, and `build/floor-contact-modular-debug-crash.txt`.
