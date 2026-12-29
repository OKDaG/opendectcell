# The analogue phone port (FON) of the FRITZ!Box 7520/7530: facts and plan

**Status: wanted (maintainer, 2026-12-29), not built.** The aim is that a phone, fax or answering machine on the box's
analogue port can make and take calls like a handset. Issue: [#16](https://github.com/openDECTcell/opendectcell/issues/16).

## 1. What is known

**Source of everything in this section:** a user's report in issue #16 (mjw99, 2026-12-21). *Observed on hardware* by them on one
FRITZ!Box 7530 (OpenWrt 25.12, chip firmware from FRITZ!OS 08.25) in a separate project that made SIP calls through the
port. The idea of a complementary bit pair for ringing and its 25 Hz rate first came from an analysis of the stock kernel
modules in that project; every value was then found or confirmed on hardware. The maintainer allowed its use on
2026-12-29. **We have not repeated any of it on our boxes.**

The port is two words of the same PCM frame that carries DECT (8 words of 16 bits, 8000 frames/s). Word numbers are raw DMA
indices, as in [stub-pcm-control-channel.md](stub-pcm-control-channel.md); values are 16-bit values.

| Function | Direction | Raw word | Value |
|---|---|---|---|
| Line power | host to chip | 4 | `0x0002` on (about 35 V measured on-hook), `0x0000` off |
| Ring | host to chip | 4 | change between `0x0002` and `0x0004` every 160 frames (25 Hz); in the pauses `0x0002`. The host makes the cadence; 2 s on and 4 s off was used |
| Hook | chip to host | 4 | bit 3 (`0x0008`) set = on-hook, clear = off-hook. Valid only while the line has power. Debounced over 8 to 12 ms |
| To the earpiece | host to chip | 5 | low byte: A-law, 8 kHz; high byte `0x00` |
| From the microphone | chip to host | 5 | low byte: A-law, 8 kHz; silence alternates between `0x55` and `0xD5` |
| Dialling | chip to host | 5 | DTMF tones in the microphone audio; the host decodes them |

It needs no mails. In that project the chip ran without our control channel, so **whether the port works while the chip is a DECT
base is not known**.

This explains two things in our own notes: the `0x4008` on raw word 4 is an idle line with the phone on-hook, and the
`0x00D5`/`0x0055` on raw word 5 is a silent microphone. The meaning of bit 14 (`0x4000`) is not known.

**Our transmit filler reaches this port.** `dect-stubd` fills unused words with `0xFF` (`txidle`, `voiceidle`), so raw word 4 carries
`0xFFFF` all the time. That sets both ring bits. What a connected phone does then is not known; card F1 finds out.

## 2. Limits

- One port, one call, narrowband (G.711 A-law).
- **7520/7530 only.** Nothing is known about the port of the 7412, 7362 SL or 7490.
- Not known: ring voltage and current, how many phones it can ring, caller ID on the phone's display, hook flash, pulse dialling.
- Off by default. The line carries a feed and a ring voltage, so nothing drives it unless the user turns it on.

## 3. Plan

| Step | What | Done when |
|---|---|---|
| F1, bench | On a 7520 with the base running and no phone connected: measure the line with today's filler, then with `0x0000` and `0x0002` on raw word 4 only. A DECT call must keep its audio each time | we know what the filler does, and whether word 4 can be used next to DECT |
| F2, bench | Connect a phone: lift, hang up, ring, listen to a tone, speak, all while the base runs | the table above is confirmed on our box, or corrected |
| F3, code | A small line driver in `dect-stubd` (`stubd_fon.c`, option `-a fon`): power, ring cadence, debounced hook, A-law both ways. Pure logic, with unit tests, as a board key that only the 7520/7530 profile has | F2 repeated with it |
| F4, code | The port as a subscriber of its own on the bridge ([bridge-interface.md](bridge-interface.md)): lift gives a dial tone, digits are collected, `call-out`, `call-in`, busy tone at the end | a call in and a call out over SIP |
| F5, code | Line choice in LuCI, internal calls between the phone and the handsets, the same through the controller | |

F1 decides the rest: if the chip does not serve the port while it is a DECT base, the plan ends there. `libopendectcell` is not
touched by F3 and F4. If F1 shows that the filler rings or disturbs a connected phone, sending `0x0000` on raw word 4 is a fix of
its own for every 7520/7530 and does not wait for the rest.
