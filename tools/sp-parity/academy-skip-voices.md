# Academy cutscene skip audio

The server sends a reliable campaign voice cut before running the skip script. It suppresses queued voice events and blocks further scripted speech during fast-forward. The client clears captions and mutes tracked speakers on the regular, attenuated and global voice channels. The mixer releases matching channels without allocating a replacement channel. Rebuild the game DLL, cgame DLL and client executable together.

## Verification

In a visible 5× Taspir II replay with the male nicsithsidious_vanilla player, saber_sidious_hd and stock humanoid overlay, the probe pressed Use at 18,600 ms of map time. The mixer logged Alora's 27alo001 on entity 521, channel 12. The client received njkvoicecut and the mixer cut that exact line. The intro skip script ran at site 103. After site 101, Alora's 27alo006 began on entity 411, channel 3. This verifies the channel transition through the running client. There was no listening comparison or live test of every scene.

The compiled regression in test-skip-voices.cjs exercises the production source fragments with stubbed engine APIs. Both the software build and the USE_OPENAL build passed. OpenAL calls were mocked. It checks pending events, multiple speakers, unrelated sounds, repeated cuts, fresh speech, captions and the campaign guard.

## Campaign replay work

The replay now approaches the Taspir II and Vjun III encounters with saber inputs. Use --require-ending on the Taspir replay check to require the corresponding choice, fight, ending and Korriban exit in order. Earlier choice-only runs do not establish ending parity. Combat deaths and OpenJK startup failures prevented new paired ending evidence. The skip probe is excluded from the camera parity count.
