# Handset compatibility

What each handset has been seen to do against openDECTcell, as of 2026-11-03. It is a reference for users ("will my
handset work, and what will it not do?") and for developers ("is this a quirk of the handset or a gap in our
stack?"). The short list is in [status.md](status.md#handsets); how October's findings were made is in
[journals/handset-compatibility-2026-10.md](journals/handset-compatibility-2026-10.md).

Every row is something seen on a real handset against a real box (`[observed]`, with the date), or it says what is
built but not seen. A blank is not a "no": it means nobody has looked. Please
[report what yours does](../CONTRIBUTING.md#reporting-a-handset-or-a-box).

## The tested handsets

| | Gigaset A540 CAT | Gigaset C430A | Gigaset AS690H | AVM FRITZ!Fon C4 |
|---|---|---|---|---|
| Standard | CAT-iq, NG-DECT Part 3 | GAP, NG-DECT Part 1 | GAP, NG-DECT Part 1 | CAT-iq |
| Profile | `gigaset-a540` | `gigaset-c430a` | `gigaset-as690h` | none |
| Registration with a PIN | yes; tries the PIN `0000` by itself first (profile) | yes | yes | yes (during development) |
| Wrong PIN | | | "PIN ungültig" on the handset, 2026-10-28 | |
| Calls in and out over SIP | yes | yes | yes | yes (during development) |
| HD voice (G.722) | yes | yes | yes | yes (during development) |
| Ciphering | yes | yes | yes | |
| Caller number on the display | yes, with line name ("via Line 1 …") | yes | yes | yes |
| Caller name | | only as text drawn by the base: a separate screen, then the ringer screen with the number | the same | |
| Call timer | at once (needs call status, sent to Part 3 only) | appears by itself after a few seconds | | |
| Date and time from the base | yes, after a reboot | no (Part 1 has no such setting) | no | |
| Phonebook from the base | yes (a 388-contact CardDAV book read, 2026-10-30); edits from the handset not yet seen on air | no (its own list only) | no | |
| Call lists | missed calls listed and marked read, 2026-10-30; accepted and outgoing not yet checked on air | no | no | |
| Internal Names list (INT) | yes, also for handsets on other cells (2026-11-02) | | **none**: the number is typed after INT | |
| Internal call, how the caller shows | "via Intern DECT" before the caller's name was sent in a `{CC-INFO}` (2026-10-28); not re-checked | shows "1" | rang for 29 s and sent nothing until the caller hung up: its red key only silences the ringer | |
| Presence when switched off in range | goes **Offline at once** (2026-11-03) | not tried | goes **Offline at once** (2026-11-03) | |
| Battery pulled | "Unresponsive", then Offline after the roaming interval and 10 minutes (2026-11-03) | | | |
| Deregister from the handset's own menu | does not work yet ([status.md](status.md)) | only a handset reset offered | only a handset reset offered | |
| Deregister from the base (web page) | yes, handset on and in range | | yes | |
| Call waiting, hold, second call | built for CAT-iq handsets, not yet tried | "busy" for a second call | "busy" for a second call | |

## What is special about each, and why

These are the few places where a handset needed something other than plain standard behaviour. Each is a profile
key, so it is data and not code ([handset-profiles.md](handset-profiles.md)).

| Handset | The habit | Profile |
|---|---|---|
| **A540** | **Rings aloud only with the full `<<CALL-INFORMATION>>`** (line, line type, call identifier, call status); a bare line id gives a silent ring. That is the standard, so it is the default and needs no key. | none |
| A540 | Tries the PIN `0000` before the one the user entered. | `reg.tries_0000_first = yes` |
| A540 | After its location registration the list change notices make it read the List of Supported Lists and give up the list session, so it never reads the Internal Names list and keeps no name. Without the notices it reads the lists by itself. | `notify = off` |
| **C430A**, **AS690H** | A caller's name shows only as display text the base draws (a Gigaset display framing), not from `<<CALLING-PARTY-NAME>>`. With stock's two-line framing the C430A showed the number line, not the name (unconfirmed). | `cc.name.method = both`, `cc.name.display` (C430A) |
| C430A, AS690H | Part 1: they must not get call status (the standard forbids it), and they have no names list. | the default for Part 1 |
| **SL450 ax** | Rings aloud only with the full `<<CALL-INFORMATION>>`, like the A540, but its own NG-DECT Part 3 report never reached the base, so the base treated its capability as unknown and sent none: a silent ring, and the end key did not reject. Reported by a user, 7520, fw 116.076.02, 2026-12-07 ([#6](https://github.com/openDECTcell/opendectcell/issues/6)). Why the report is missing is not known yet. | `trust.terminal_capability = no`, `cap.ngdect = part3` |

## What we learned about reading these results

- **Most differences were our own non-conformance.** In October every difference that looked like a vendor quirk
  (the A540 refusing calls, the silent ring) turned out to be something we did not send the way the standard
  says; the FRITZ!Fon C4 tolerated it and the Gigasets did not. That is why the library implements the standard
  and the per-handset exceptions are small, data-only profiles. The reasoning and the runs are in
  [journals/handset-compatibility-2026-10.md](journals/handset-compatibility-2026-10.md).
- **Check the standard first.** A handset that "does not work" is a gap in our stack until a second, conformant
  handset needs genuinely different behaviour. Only then does it become a profile key.
- **Part 1 and Part 3 handsets differ in what they can show at all** (names list, call status, date and time,
  phonebook), not in whether they work. A missing feature on a Part 1 handset is usually the handset.

## Handsets that are not plain GAP or CAT-iq

Some handsets register but do not do more. They may be strict about things the standard leaves optional, or use
manufacturer-specific commands. [vendor-specific-support.md](vendor-specific-support.md) is the plan for finding out
what they need, and [handset-variation-catalog.md](handset-variation-catalog.md) lists every variation of the basic
functions that the standards permit, with what we can send today.

### The Motorola O201

Seen 2026-11-05 on a standalone 7412 under a random identity, and registered with the controller. It is GAP only and
narrowband only; it reports no terminal capability or model. Three things were needed, and each is data now:

| What it does | Why | Profile key |
|---|---|---|
| Releases an incoming {CC-SETUP} with basic service 0x88 (wideband) after about 380 ms, <<RELEASE-REASON>> 0x0E ("partial release", EN 300 175-5 §7.6.7); rings on 0x80 | it refuses the wideband setup | `cc.basic_service = basic` |
| Plays no audio on a call it places until our first answer carries <<PROGRESS-INDICATOR>> "in-band information available" (cause 8); audio at once with it (3 of 3 calls) | EN 300 175-5 §9.3.1.4 lets a PT keep its receive path closed without it | `cc.progress_in_band = yes` (API 159) |
| Ends every call with reason 0x0E, whatever the reason | generic for this handset, not a fault | none |

Not needed (tried and ruled out): a CONNECT-ACK variant, the vendor element `7b 02 80 04` it sends in its SETUP. Open: its
display shows the number and its own "Externer Anruf", not the caller's name; it waits about 3 s after the last digit
(`dialwait`, the same for every handset). It keeps a base entry for each identity it registered with; delete the unused one in its menu.
The run that found this: [vendor-specific-support.md §7.7](vendor-specific-support.md).

### The AVM FRITZ!Fon C6

Two C6 on a FRITZ!Box 7490 (OpenWrt 25.12.6, STUB 07.63), profile `avm-fritzfon-c6`. Calls in and out over SIP work,
with audio both ways and G.722 (2026-12-17). What it does with the base's lists and names, seen on one of the two on
2026-12-24:

| What it does | What that means |
|---|---|
| Its <<TERMINAL-CAPABILITY>> profile octets are `02 00 00 00 00 40 92`, the same as the C4's: GAP, "no emission", NG-DECT Part 1, re-keying (EN 300 175-5 V2.9.1 §7.7.41) | it does **not** report NG-DECT Part 3, and no packet data or Light Data Services either. So we send it no list change notice. It does not mean that it has no list access, see below |
| Opening its phonebook sends nothing over the air; the phonebook is empty or shows an error | it does not ask the base for a contact list by itself; probably it shows its own, empty copy (*assumed*, [CR 7490/A-0024 §3.1]) |
| Its INT key places an internal call (basic service 0x98); it opens no list session | it does not read the Internal Names List |
| After `rename` on the base it still shows its own "FRITZ!Fon" | our name for a handset is only served in the Internal Names List |

In its {LOCATE-REQUEST} it sends an <<ESCAPE-TO-PROPRIETARY>> with EMC 0x0B74. Its sub-element 0x03 is `03 08 5e 04`:
hardware 0x0803, firmware word 0x045E (*observed*; the layout is from [CR 7490/A-0024 §1.2]).

The table is what it does without a vendor module. In a build with `VENDOR=avm` the profile's `vendor.module` and
`vendor.announce` serve it as the vendor's 7490 host does ([CR 7490/A-0022], [CR 7490/A-0024]). Observed on 2026-12-24 and 25
on one of the two (hardware 0x0803, firmware word 0x045E):

| Function | State |
|---|---|
| Name | works: the home screen shows the name given on the base (tag 0x82) |
| Clock | works: home screen with time and date after the vendor's message (tag 0x84, local time). The user reported no time while it got only the standard's {FACILITY} |
| Phonebook, names | works: after a list change notice (tag 0x94) it reads the Contact List, two proprietary fields and a title, and shows the names, umlauts too. A change in the list reaches it without a restart. The checksum it reports of its copy (tag 0x0A) is the one of [CR 7490/A-0025 §4.4]; when it matches we send no notice |
| Phonebook, dialling | works, speech both ways: the phonebook key starts a service call (0x27), the green or the speaker key names the entry (tag 0x3F, keys 0x80 and 0x8B) and we place the call. With the messages of [CR 7490/A-0027 §1] the C6 leaves its phonebook and shows the name and number we send, after a short "Funktion benötigt aktuelle FRITZ!Box". In G.726, the codec of the service call, there was no speech in either direction, whatever else we sent. After a {CC-SERVICE-CHANGE} to G.722 right after dialling, which it accepts, the speech path in G.722 and {IWU-INFO} from both sides (TS 102 527-1 §7.3.4, [CR 7490/A-0027 §4]) there is. After the speaker key we switch the loudspeaker on once the far end answers (tag 0x22, `02 10 22`); `22 01 02` before dialling left the call silent |
| Normal calls | work, also while the base introduces itself (`vendor.announce = yes`). The C6 then opens the service call ahead of need and sends a number dialled by hand inside it; with {CC-CALL-PROC} and {CC-ALERTING} carrying `1E 02 80 88` and one bare {CC-CONNECT} ([CR 7490/A-0028 §2]) there is speech both ways. An incoming call ends the open service call first, the link is released and the C6 paged; it rang quickly, with speech both ways |
| Phonebook, several numbers, OK and "Optionen" | the right arrow (key 0x83 with tag 0x3F) shows the entry's numbers with their kinds, up and down choose one (*observed* 2026-12-26). The screen is ours: the vendor's host draws one too, what it looks like is not known here. OK (0x9A) and "Optionen" (0x89) lead to the same screen (code and tests; not seen on the air). Adding, changing and deleting an entry on the handset is not served |
| Caller's name | works, umlauts too, with `cc.name.alphabet = latin1`: the C6 reads one octet per character, a UTF-8 name showed its umlaut wrong (*observed* 2026-12-26) |
| The base's name | with `basename=` (option `base_name`) the C6 shows it in its list of bases instead of "Basis 2". A registered C6 took it while the registration window was open, without registering anew (*observed* 2026-12-26) |
| Counters "Anrufe" and "Nachrichten" | sent (tag 0x81, [CR 7490/A-0026]). Without an answering machine "Nachrichten" shows a dash, as on the vendor's host. One missed call shows as "Anrufe 1", and the message key blinks. We also send that there is something new (tag 0x82, 0x09) and the symbols (tag 0x85); the C6 acknowledges both |
| Keys "Anrufe" and message | work, *observed* 2026-12-25, **once the C6 is registered anew**: it remembers whether the {ACCESS-RIGHTS-ACCEPT} had the <<MODEL-IDENTIFIER>> `78 03 0B 74 01`, and without it both keys do nothing ([CR 7490/A-0031 §A.1]). It asks for screen 0x29 (calls) if the version word in our {LOCATE-ACCEPT} is 0x0340 or higher, else and with the message key for 0x03 (inbox). The base draws both lists itself in <<MULTI-DISPLAY>> and gets every key ([CR 7490/A-0030 §3]): up and down, "Zurück", "Anrufen" or the green key to call back, speech both ways. Other than the vendor's: no lines between the days, no "Optionen", the messages themselves cannot be opened |
| Door call with the camera's picture | works, *observed* 2026-12-25 with a mobile phone entered as the door station (`-a door=NUMBER`), its picture from a real one, again **only once the C6 is registered anew** for the call itself: title, picture, "Annehmen" and "Tür öffnen" (`dooropen=`), speech both ways in G.722. The C6 leaves hanging up to the base (key 0x81). The picture is a JPEG of 240 x 253 pixels, sent while the handset rings over a data channel in the long slot (`vendor_avm_data.c`, `stubd_door.c`; [CR 7490/A-0029], [CR 7490/A-0031 §A.3]); about 2 s to fetch it (`doorget=`, `tools/door-picture.sh`) and 2 s to send it. "Tür öffnen" answers and sends the digits to the far end. With a real door station (Metzler VDM10, registered at a FRITZ!OS box that passes its call on to a SIP line of ours) picture, name, speech both ways and opening the door work (*observed* 2026-12-26); not tried yet: one that calls the base without such a box |

So the profile sets `vendor.announce` to `yes`. Without it name, clock and counters still work; the phonebook does not, the C6
says "Funktion benötigt aktuelle FRITZ!Box".

A C6 that was registered before the base sent that code has to be registered again, once. The base sends it with the profile picked
when the window is opened (`register-window seconds=N profile=avm-fritzfon-c6`), or that of the record the handset registers into.

Not checked yet: whether the caller's name shows on an internal call between two C6.

## Adding a handset

1. Register it, call in and out, and note what you see (the report form in [../CONTRIBUTING.md](../CONTRIBUTING.md)).
2. If something needs special treatment, write a profile file ([handset-profiles.md](handset-profiles.md),
   [../profiles/README.md](../profiles/README.md)) and check it with `dect-stubd --check-profile FILE`.
3. Add a column here with what you observed, each cell dated and from a real handset.
