# AVM FRITZ!Fon C6.
format = 1
id = avm-fritzfon-c6
kind = device
extends = avm
name = "AVM FRITZ!Fon C6"
source = "FRITZ!Box 7490 (OpenWrt 25.12.6, STUB 07.63), 2026-12-17; [CR 7490/A-0022], [CR 7490/A-0023]"
# source: observed 2026-12-17 on a 7490: the C6 brings up a link of its own every minute or so and holds it for 19 to 43 s,
# source: repeating a vendor {CC-FACILITY} on TV 6 (EMC 0x0B74) every 3 s; we disregard it (EN 300 175-5 section 10.4.2.3).
# source: With the link up it answered none of 7 pages: an incoming call did not ring.
# source: The vendor's 7490 host sends the SETUP over a link that is up, no page and no release ([CR 7490/A-0022] section 4.2),
# source: with the same audio mails as after a page ([CR 7490/A-0023] section 2).
# source: With lce.ring_on_link = setup the C6 rang on 4 of 4 calls that found its link up (3 with -a ringlink, 1 with this profile),
# source: G.722, audio both ways.
# source: Only tested on the 7490.
lce.ring_on_link = setup
# source: The C6 reads a caller's name one octet per character: a UTF-8 name showed its umlaut wrong (observed 2026-12-26, 7490,
# source: one C6). The vendor's texts for it are ISO 8859-1 ([CR 7490/A-0030] section 3.4).
cc.name.alphabet = latin1
# source: The vendor's own messages (acknowledgement, name, contacts changed): [CR 7490/A-0022], [CR 7490/A-0024]. Only in
# source: a build with VENDOR=avm.
vendor.module = avm
# source: Without the introduction the C6 answers its phonebook key with "Funktion benoetigt aktuelle FRITZ!Box"; with it,
# source: it reads the Contact List and shows it (observed 2026-12-24, 7490, one C6, firmware word 0x045E).
# source: Calls from that phonebook, dialled by hand and incoming have speech both ways with the introduction (observed 2026-12-24).
# source: Its keys for calls and messages, and answering a door call, work only once it was registered at a base that introduces
# source: itself in the {ACCESS-RIGHTS-ACCEPT} ([CR 7490/A-0031] section A.1; observed 2026-12-25): register it again after this change.
vendor.announce = yes
