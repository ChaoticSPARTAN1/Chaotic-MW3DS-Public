# Silent HOME banner theme

The user's report reproduces in the packaged banner: the prior three-second
stereo PCM has peak and RMS **zero**. The previous two private preview clips
are also silent. Earlier receipts compared the PCM to another excerpt made
with the same filter ordering; byte equality did not establish audible music.

`make-banner.ps1` used output-side `-ss 7` together with an audio fade ending
at three seconds. FFmpeg filtered the original timeline before discarding
those first seven seconds, so the retained excerpt was entirely silent.
The fix explicitly trims the source, resets audio timestamps to zero, then
applies gain and short fades to a **2.9-second** clip starting at seven seconds.
The source music and generated audio remain private, ignored build files.

The private SMDH also omitted extended-banner bit `0x20`. Packaging now
explicitly sets `visible,allow3d,recordusage,extendedbanner` (`0x125`), and its
default private title version advances from 1 to 2. The title ID remains
`000400000F3D5000`. See the format references for
[SMDH flags](https://www.3dbrew.org/wiki/SMDH) and
[stereo banner audio of at most three seconds](https://3dbrew.org/wiki/CBMD).
The observed zero PCM is the established cause; the missing flag is an
additional corrected metadata defect. Physical playback is still unverified.

## Verification and staged installer

`tools/build/check-home-banner.py` rejects the old SMDH. With a corrected SMDH,
it also rejects the old silent banner. The new packaged CIA passes channel,
sample-reference, duration, audible-level, source-PCM and ExeFS hash checks:

- 22,050 Hz stereo PCM16; 63,945 frames; exactly 2.9 seconds.
- Peak 13,058; RMS 1,961.32, against the prior peak/RMS of zero.
- The installed icon and banner exactly match their checked inputs.
- The CIA's title version is 2; its title ID is unchanged.
- The compressed `.code`, logo and extended header exactly match the deployed
  D42B program. Icon artwork and other SMDH fields are unchanged.

Private evidence and the extracted CXI are under
`build/banner-audio-fix-20261015/`; receipt:
`build/home-banner-audio-latest-result.json`. `build/MW3DS-Latest.cia` and
`build/MW3DS-Latest-SD-Update.zip` now contain the corrected banner. ZIP CRC,
CIA bytes and all 175 existing compatible data assets are verified. The old
CIA/ZIP/banner/icon are backed up in that evidence folder.

The card was absent when the corrected installer was staged. Check the receipt
for subsequent SD deployment; local readiness does not prove it was copied or
installed. No save or settings file is included in the update.
