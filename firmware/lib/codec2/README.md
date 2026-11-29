# Codec2 (vendored)

Speech codec by David Rowe, from https://github.com/drowe67/codec2 (commit 310777b).
Licensed under the GNU LGPL 2.1 (see COPYING); not under Groundwave's MIT licence.

Only the speech-codec sources are included. The codebook tables are generated from upstream's
`src/codebook/*.txt` by `firmware/tools/vendor_codec2.py`. To update or replace this library,
re-run that script; the firmware links it as an ordinary PlatformIO library.
