#!/bin/sh
# The PC twin's scenarios, one after the other (each a start of the FM-1; some on the flash the one before left).
#   host/twin.sh [MONKEY_SECONDS] [SEEDS]
set -u
T=./build/twin; O=build/tw
export ASAN_OPTIONS=detect_leaks=0:handle_segv=0:allow_user_segv_handler=1:handle_sigfpe=0
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
MS=${1:-120}; SEEDS=${2:-"1 2 3"}; CUTS=${CUTS:-"11 12 13 14 15 16 17 18"}
fail=0
same() {  # the state a scenario saved, found again by the next start
  if diff -q $O/$1/end-state.txt $O/$2/boot-state.txt > /dev/null 2>&1; then printf '%-22s ok  the state saved came back\n' "$1 = $2"
  else printf '%-22s FAIL\n' "$1 = $2"; diff $O/$1/end-state.txt $O/$2/boot-state.txt | head -6; fail=1; fi
}
run() {   # name scenario flash_in seed
  mkdir -p $O/$1
  if timeout 900 $T $2 $O/$1 $3 ${4:-1} > $O/$1/log.txt 2>&1; then r=0; else r=$?; fi
  printf '%-22s %s  %s\n' "$1" "$([ $r = 0 ] && echo ok || echo "FAIL ($r)")" "$(grep '^TWIN:' $O/$1/log.txt | tail -1 | cut -c7-)"
  [ $r = 0 ] || { fail=1; grep -E "FAIL|ERROR|runtime error|TWIN: the|!! TWIN" $O/$1/log.txt | head -8; }
}
# the start, the pages
run boot boot -
TWIN_DRAW_US=1500 run boot-slow boot -     # each tile drawn costing the CPU 1.5 ms, as on the FM-1
TWIN_DRAW_US=1500 run vis-slow vis -
run vis vis -
run reboot reboot $O/boot/flash.bin
same boot reboot
run rescue rescue $O/boot/flash.bin
run crumb crumb -                        # the restart report
run charge charge -                      # the battery's level on the charger and off it
run load load -                          # MENU > LOAD
run pages pages -
run pagetrk pagetrk -                    # every page of every button on every track; another track chosen: the same page, or one it has
python3 tools/pagemap.py $O/pagetrk/log.txt | tail -20; python3 tools/pagemap.py $O/pagetrk/log.txt > /dev/null || fail=1   # against the manual's map
run asks asks -                          # what would lose something is asked twice, what loses nothing is done at once
run values values -                      # each value as its page writes it: the web editor writes the same
node tests/values_test.js web/editor.html $O/values/log.txt || fail=1
run pagekeys pagekeys -                    # the keys play on every page but the five whose keys have a role
run pagesafe pagesafe -                  # PRESETS on every page, MENU's knobs over any page, GRID while it records, no question answered by its own turn
run selwalk selwalk -                    # every button's pages, SELECT right and left
run instpages instpages -                # each track's sound pages, drawn
run play play -
run play-reboot reboot $O/play/flash.bin
same play play-reboot
run settings settings $O/boot/flash.bin
run settings-reboot reboot $O/settings/flash.bin
same settings settings-reboot
run calib calib -
run calib-reboot reboot $O/calib/flash.bin
same calib calib-reboot
# HALO
run halosound halosound -                # its SOUND knob: the voice's name and level with it
TWIN_HALF_US=3500 TWIN_DRAW_US=300 run halopre halopre -   # PRESETS turned fast: no half late
run haloadsr haloadsr -                  # ENV, its ADSR in real times over the sound's own, the curve wherever it is moved from
run halomute halomute -                  # heard on one key: ARP, ATK at the top, OMNI with no chord yet
run filtshut filtshut -                  # a controller never shuts its filter unseen
run omni omni -                          # OMNI: black keys chords, white keys notes, by keys, MIDI and pads, recorded, saved
run omnisplit omnisplit -                # SPLIT, and nothing of one mode in the other
run omnibass omnibass -                  # ACID over OMNI's chords: no wrong note, held over a change or struck just before it
run omniauto omniauto -                  # OMNI's banks of progressions, AUTO in time, recorded, left to the clip
run omniharp omniharp -                  # HARP: the white keys arpeggiated, over AUTO, recorded, during a save
run omnigliss omnigliss -                # GLISS: each preset by keys, strum, AUTO, clip
run omnistrum omnistrum -                # STRUM: each mode, rhythms, AUTO, GLISS, recorded, by the clip
run omniglissa omniglissa -              # its chords under AUTO, by HALO's clip: linked, on time
run omniglissb omniglissb -              # each preset in its other MODE (LINK, STRIKE)
# DUST
run dustmodes dustmodes -                # SAMPLE SLICE KIT kept as chosen
run dustslot dustslot -                  # a slot of yours in each MODE; its name and level there again at the next start
run dustslot-reboot reboot $O/dustslot/flash.bin
same dustslot dustslot-reboot
run kitsheet kitsheet -                  # a KIT of yours and its cells' sheet
run dustgrid dustgrid -                  # SEQ on DUST's KIT: the grid, a sound a row by its name
run sample sample -
run sample-reboot reboot $O/sample/flash.bin
run starter starter -                    # the sounds DUST comes with: there at the first start, heard, erased for good
run starter2 starter2 $O/starter/flash.bin
run starterfull starterfull -            # samples of yours there already: not touched
for s in $SEEDS 31 32 33 34; do run startercut-$s startercut - $s; run startercut2-$s startercut2 $O/startercut-$s/flash.bin $s; done
# ACID, PULSE
run acidflt acidflt -                    # ACID's FILTER, the 303's and the other synths', on EDIT, kept, heard
run acidriff acidriff -                  # RIFF, ACID's arpeggiator: its pages, one voice, slides, accents, HOLD, REC, a save, kept
run drums285 drums285 -                  # the drums' gestures, the hits lit, HOME held: the menu
run shape shape -                        # each drum sound's TONE RESO DRIVE PUNCH, kept by the project
run dmixer dmixer -                      # PULSE's MIX (LEVEL PAN MUTE)
run dswing dswing -                      # a swing and seven levels a sound
run dsample dsample -                    # each cell's MODEL and its name
run ukit ukit -                          # PULSE is all synthesis: a sample slot is never a drum kit (nothing saved: no reboot)
run ukits ukits -                        # INIT, your 4 kits, kept with the project
run kitclip kitclip -                    # the kit is its clip's: a cell turned never writes into another's
# the sounds, the effects
run sounds sounds -                      # a DX7 bank's voices by name, SOUNDS, the favourites, the lights
run sounds-reboot reboot $O/sounds/flash.bin
same sounds sounds-reboot
run ownthings ownthings -                # NEW during a mix lock, your sounds on their own track, MOTION REC in one undo
run fx fx -
run fxpages fxpages -                    # FX > DIST and CHORUS, their knobs, on PULSE too, kept
run dlytime dlytime -                    # the delay in time at every tempo, ECHO let go
run duck duck -                          # DUCK, each synth track's depth and LEN, kept, heard
run glue glue -                          # GLUE, a track out, kept; the tracks' meter at work
run colour colour -                      # COLOUR, flat in a new project, TILT LOW DRIVE set and kept
run nan nan -                            # a value gone wrong in the effects: a block silent, the sound back
TWIN_SECS=60 run punch punch -           # the punch-ins chained, FX held or locked
TWIN_SECS=60 TWIN_LOCK=1 TWIN_DRAW_US=1500 run punch-lock punch -
run punchsnd punchsnd -                  # FX + 1/4 on SOUNDS, at 40 BPM too
TWIN_SECS=30 TWIN_HALF_US=4300 run punchbig punchbig -   # as fast as hands go on the fullest project, a heavy sound
# recording, the clips, the song
run record record -
run record-reboot reboot $O/record/flash.bin
same record record-reboot
run recsave recsave -                    # REC armed, SAVE > PROJECT still saves
run freetake freetake -                  # the free take: REC pressed late on the "1", every hit on its step
run recmodes recmodes -                  # WRITE and PASS, the motion held, GLISS in a clip, OMNI's echo
run quantrec quantrec -                  # REC's grid, the take kept as played
run chordrec chordrec -                  # a SEL chord recorded whole, STRUM both ways
run groove groove -                      # motion rec as locks, faders taken over softly, SAVE flashes while unsaved, GLUE COLOUR DUCK from the editor
run arpall arpall -                      # ARP on every synth track, stopped and playing
run allend allend -                      # every note ends: ARP turned on under held keys, KBD HOLD past 16 notes, ALL NOTES OFF
run seqblocks seqblocks -                # SEQ held: the blocks of 16 steps
run noteprob noteprob -                  # NOTES 2: a step's DECAY, RATCH, PROB
run patlen patlen -                      # a clip's length from the pages
run kept kept -                          # notes given up in a busy bar: only those least missed
run clipknobs clipknobs -                # CLIPS, a clip held + a knob: ERASE SIZE PITCH SHIFT, one undo a hold
run scenes scenes -                      # the scenes, their names and colours from the editor, kept with the project
run sections sections -                  # a pattern changes only when saved
run songeng songeng -                    # a song changing a track's engine: step 1 heard each bar
TWIN_BYTE_NS=500 TWIN_HALF_US=3000 TWIN_DRAW_US=1500 run patswitch patswitch -   # 8 switches on the bar, each its own sound: heard at once, no half late
# saving
run saveproj saveproj -                  # SAVE > PROJECT (SAVE, NEW)
run keptproj keptproj -                  # a project this firmware cannot read (a newer one's): never saved over by itself
run savepat savepat -                    # patterns saved while it plays, the autosave with PLAY: no erase, no cut
run savestutter savestutter -            # a save while it plays: no half with the flash off
TWIN_ERASE_MS=300 run oversave oversave -   # CPU OVERLOAD during a slow erase: said once the window is back
TWIN_BYTE_NS=500 TWIN_HALF_US=3000 TWIN_DRAW_US=1500 run savecrackle savecrackle -   # no half late (a crackle) saving, opening, NEW, the pages, playing; a save that must erase waits for the stop
run banksave banksave -                  # a save under every factory sound (nothing reads the window)
# what the pages cost the sound
TWIN_EV_NS=80 TWIN_BYTE_NS=500 TWIN_HALF_US=4300 TWIN_DRAW_US=1000 run pagecost pagecost -   # each page of a full project, playing a heavy sound: no half late
TWIN_HALF_US=3500 TWIN_DRAW_US=300 run uicost uicost -   # what the screen costs: a click seen in time, no half late
TWIN_C1FAIL=400 run core2 core2 -        # the second core lost once (a job over 4 ms): started again, not every voice on the first till a power-off
# MIDI, the web editor
run midi midi -
run midiimp midiimp -                    # notes from the editor (a MIDI file) heard, each track alone
run midi2 midi2 -                        # every track's channel (CCs, bend, pedal, programs), MIDI LEARN of CC 1 / 11, the pressure, notes out, REMOTE, FX channel
run surf surf -                          # a controller's programs by the TRS jack: the track follows, PULSE groups, HALO chords
run surfsafe surfsafe -                  # no pad empties the clips; what MIDI holds ends; pressure, bend, REC
run midimap midimap -                    # every CC on every channel, against the manual's map
python3 tools/midimap.py $O/midimap/log.txt | tail -20; python3 tools/midimap.py $O/midimap/log.txt > /dev/null || fail=1
run follow follow -                      # a value set from the web editor shows its page on the FM-1
run pulseplay pulseplay -                # notes typed track by track, then PLAY: they stay
run editor editor -
run editor-reboot reboot $O/editor/flash.bin
same editor editor-reboot
run editor2 editor2 -
run editor2-reboot reboot $O/editor2/flash.bin
same editor2 editor2-reboot
# the power cut at any moment of a save: the copy before stays whole
run bigproj bigproj -                    # the fullest project the sequencer holds: saved, opened, the same
run bigproj-reboot reboot $O/bigproj/flash.bin
same bigproj bigproj-reboot
for s in $SEEDS 21 22 23 24 25 26; do
  run bigcut-$s bigcut $O/bigproj/flash.bin $s
  run bigaftercut-$s aftercut $O/bigcut-$s/flash.bin $s
done
for s in $SEEDS $CUTS; do
  run cut-$s powercut $O/record/flash.bin $s
  run aftercut-$s aftercut $O/cut-$s/flash.bin $s
done
# hands anywhere
for s in $SEEDS; do TWIN_DENORM=1 TWIN_SECS=$MS run monkey-$s monkey - $s; run monkey-$s-reboot reboot $O/monkey-$s/flash.bin; same monkey-$s monkey-$s-reboot; done
exit $fail
