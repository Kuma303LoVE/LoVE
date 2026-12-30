# The MIDI CC map

<!-- written by docs/manual/sheets.py from docs/manual/midi.py: change that one -->

<h2>Channels and shared CCs</h2>
<p>A setting has <b>one CC</b>, the same whatever the controller. Pick the track’s <b>channel</b>, then the setting’s <b>CC</b>. Nothing to set on the FM-1: MIDI IN stays on <b>TRACKS</b>.</p><h3>Channels</h3><table><thead>
<tr><th>Channel</th><th>Track</th><th>What happens</th></tr></thead><tbody>
<tr><td>1 · 2 · 3 · 4</td><td>DUST · HALO · ACID · PULSE</td><td>the value applies at once, the screen stays as it is: for a computer or a sequencer (PULSE listens to channel 10 too)</td></tr>
<tr><td>11 · 12 · 13 · 14</td><td>DUST · HALO · ACID · PULSE</td><td>for a controller in your hands: the FM-1 goes to the track, a value starts from where it stands and follows the knob from the first step, the screen shows up to 4 settings at a time</td></tr>
<tr><td>15</td><td>the pads</td><td>punch-ins, clips, scenes, chords</td></tr></tbody></table><p><b>Keyboard</b>: leave it on channel 1: it plays the chosen track. (A sequencer that plays channels 2 to 4 too: channel 1 is then DUST.) This holds for a controller plugged into the TRS MIDI in.</p><h3>CCs shared by every track</h3><table><thead>
<tr><th>CC</th><th>Setting</th><th>Good to know</th></tr></thead><tbody>
<tr><td>7 · 11</td><td>LEVEL</td><td>the track’s volume</td></tr>
<tr><td>10</td><td>PAN</td><td>64 = centre</td></tr>
<tr><td>14</td><td>LO CUT</td><td>0 = open</td></tr>
<tr><td>19</td><td>HI CUT</td><td>127 = open</td></tr>
<tr><td>93 · 94 · 91</td><td>CHORUS · DELAY · REVERB</td><td>effect sends</td></tr>
<tr><td>1</td><td>MOD</td><td>how much of the LFO is heard (not PULSE)</td></tr>
<tr><td>64</td><td>SUSTAIN</td><td>64 or more: held</td></tr>
<tr><td>74 · 71</td><td>CUTOFF · RESONANCE</td><td>the sound’s, if it has them; CC 74 otherwise sets the track’s filter (64 = neutral)</td></tr>
<tr><td>73 · 75 · 72</td><td>ATK · DEC · REL</td><td>as CC 47, 48, 50</td></tr>
<tr><td>106 · 107 · 108 · 109</td><td>STOP · PLAY · REC · TAP</td><td>on channel 1, from the TRS in only: the FM-1’s buttons, on the press</td></tr>
<tr><td>114 · 112</td><td>SELECT · PRESETS</td><td>as SELECT and PRESETS on the FM-1; on channel 1, from the TRS in only.</td></tr>
<tr><td>76 · 5</td><td>LFO RATE · GLIDE</td><td>as CC 55, 81</td></tr>
<tr><td>0 + Program Change</td><td>THE SOUND</td><td>DUST: your filled slots, in order; PULSE: its 10 kits; HALO and ACID: the FACTORY list of SOUNDS, then your own sounds. CC 0 sent first: 8 for your sounds, 9 to 12 for HALO’s DX7 voices (32 a bank)</td></tr>
<tr><td>120 · 123 · 121</td><td>ALL OFF · RESET</td><td></td></tr></tbody></table><h3>The mixer, on any channel</h3><table><thead>
<tr><th>CC</th><th>DUST · HALO · ACID · PULSE</th></tr></thead><tbody>
<tr><td>20 · 21 · 22 · 23</td><td>LEVEL</td></tr>
<tr><td>24 · 25 · 26 · 27</td><td>LO CUT (ACID: RES)</td></tr>
<tr><td>28 · 29 · 30 · 31</td><td>HI CUT (ACID: CUT)</td></tr></tbody></table>

<h2>DUST, HALO, ACID: every setting</h2>
<p>Channel 1 or 11 for DUST, 2 or 12 for HALO, 3 or 13 for ACID. A dot: this track has no such setting. The names are the screen’s.</p><table><thead>
<tr><th>CC</th><th>DUST</th><th>HALO</th><th>ACID</th></tr></thead><tbody>
<tr><td>39</td><td>·</td><td>ALG</td><td>CUT</td></tr>
<tr><td>40</td><td>TUNE (SAMPLE) · SLICES</td><td>GRIT</td><td>RES</td></tr>
<tr><td>41</td><td>BITS · START</td><td>BRIGHT</td><td>ENV</td></tr>
<tr><td>42</td><td>LOOP · PITCH</td><td>RATIO</td><td>DEC</td></tr>
<tr><td>43</td><td>CUT · TRIG</td><td>MOTION</td><td>ACCENT</td></tr>
<tr><td>44</td><td>BACK (SLICE)</td><td>VELO</td><td>WAVE</td></tr>
<tr><td>45</td><td>DRIVE · DECAY</td><td>WIDTH</td><td>DRIVE</td></tr>
<tr><td>46</td><td>TONE (SLICE)</td><td>SOUND</td><td>SLIDE</td></tr>
<tr><td>47</td><td>ATK</td><td>ATK</td><td>SOFT</td></tr>
<tr><td>48</td><td>DEC</td><td>DEC</td><td>ACCDEC</td></tr>
<tr><td>49</td><td>SUS</td><td>SUS</td><td>PW</td></tr>
<tr><td>50</td><td>REL</td><td>REL</td><td>SAT</td></tr>
<tr><td>51</td><td>ENV > FILTER</td><td>·</td><td>·</td></tr>
<tr><td>52</td><td>ENV > PITCH</td><td>ENV > PITCH</td><td>·</td></tr>
<tr><td>54</td><td>TRIM</td><td>TRIM</td><td>TRIM</td></tr>
<tr><td>55</td><td>LFO RATE</td><td>LFO RATE</td><td>LFO RATE</td></tr>
<tr><td>56</td><td>LFO WAVE</td><td>LFO WAVE</td><td>LFO WAVE</td></tr>
<tr><td>57</td><td>LFO PHASE</td><td>LFO PHASE</td><td>LFO PHASE</td></tr>
<tr><td>58</td><td>LFO FADE</td><td>LFO FADE</td><td>LFO FADE</td></tr>
<tr><td>59</td><td>LFO > PITCH</td><td>LFO > PITCH</td><td>·</td></tr>
<tr><td>60</td><td>LFO > FILTER</td><td>LFO > FILTER</td><td>LFO > FILTER</td></tr>
<tr><td>61</td><td>·</td><td>LFO > GRIT</td><td>·</td></tr>
<tr><td>62</td><td>LFO > AMP</td><td>LFO > AMP</td><td>FM</td></tr>
<tr><td>63</td><td>LFO SYNC</td><td>LFO SYNC</td><td>LFO SYNC</td></tr>
<tr><td>77</td><td>LFO TRIG</td><td>LFO TRIG</td><td>LFO TRIG</td></tr>
<tr><td>78</td><td>LFO POL</td><td>LFO POL</td><td>LFO POL</td></tr>
<tr><td>79</td><td>ENV SYNC</td><td>·</td><td>RANGE</td></tr>
<tr><td>80</td><td>VOICES</td><td>VOICES</td><td>VOICES</td></tr>
<tr><td>81</td><td>GLIDE</td><td>GLIDE</td><td>·</td></tr>
<tr><td>82</td><td>GLIDE TYPE</td><td>GLIDE TYPE</td><td>PEDAL</td></tr>
<tr><td>83</td><td>NOTE</td><td>NOTE</td><td>NOTE</td></tr>
<tr><td>84</td><td>·</td><td>ADSR ON / OFF</td><td>·</td></tr>
<tr><td>85</td><td>DETUNE</td><td>DETUNE</td><td>·</td></tr>
<tr><td>86</td><td>·</td><td>·</td><td>FILTER (DIODE PURE ANALOG MINI MS20 SEM JUNO WASP)</td></tr>
<tr><td>87</td><td>DIST</td><td>DIST</td><td>DIST</td></tr>
<tr><td>88</td><td>INSERT TYPE</td><td>INSERT TYPE</td><td>INSERT TYPE</td></tr>
<tr><td>89</td><td>INSERT KNOB 2</td><td>INSERT KNOB 2</td><td>INSERT KNOB 2</td></tr>
<tr><td>90</td><td>INSERT KNOB 3</td><td>INSERT KNOB 3</td><td>INSERT KNOB 3</td></tr>
<tr><td>102</td><td>INSERT KNOB 4</td><td>INSERT KNOB 4</td><td>INSERT KNOB 4</td></tr>
<tr><td>103</td><td>INSERT MIX</td><td>INSERT MIX</td><td>INSERT MIX</td></tr>
<tr><td>104</td><td>TRANCE MODE</td><td>TRANCE MODE</td><td>TRANCE MODE</td></tr>
<tr><td>105</td><td>TRANCE PAT</td><td>TRANCE PAT</td><td>TRANCE PAT</td></tr>
<tr><td>106</td><td>TRANCE RATE</td><td>TRANCE RATE</td><td>TRANCE RATE</td></tr>
<tr><td>107</td><td>TRANCE DEPTH</td><td>TRANCE DEPTH</td><td>TRANCE DEPTH</td></tr>
<tr><td>108</td><td>·</td><td>ATK</td><td>SUB</td></tr>
<tr><td>109</td><td>·</td><td>DEC</td><td>TRACK</td></tr>
<tr><td>110</td><td>·</td><td>SUS</td><td>MUFFLE</td></tr></tbody></table><h3>DUST: four faders that follow the MODE</h3><table><thead>
<tr><th>CC</th><th>SAMPLE</th><th>SLICE</th><th>KIT (the cell played)</th></tr></thead><tbody>
<tr><td>15</td><td>ATK</td><td>PITCH</td><td>VOLUME</td></tr>
<tr><td>16</td><td>DEC</td><td>DECAY</td><td>PITCH</td></tr>
<tr><td>17</td><td>SUS</td><td>TONE</td><td>DECAY</td></tr>
<tr><td>18</td><td>REL</td><td>START</td><td>the kit’s TONE</td></tr></tbody></table><p>In the table, two names with a dot between: in SAMPLE mode, then in SLICE or KIT. The sound itself is picked by Program Change, not by CC.</p><p><b>HALO</b>: ATK, DEC, SUS and REL (CC 108, 109, 110, 50; also 47, 48, 49) set the DX7 sound’s envelope, in real times. Each starts from the sound’s own value, which the screen shows with its curve; untouched, the sound stays as it is.</p>

<h2>PULSE</h2>
<p>Channel 4, 10 or 14.</p><h3>By group</h3><table><thead>
<tr><th>Group</th><th>Sounds</th><th>Volume</th><th>Decay</th><th>Tone</th></tr></thead><tbody>
<tr><td>KICKS</td><td>KICK KICK2</td><td>15</td><td>33</td><td>116</td></tr>
<tr><td>SNARES</td><td>SNARE CLAP RIM SNR2</td><td>16</td><td>34</td><td>117</td></tr>
<tr><td>CYMB</td><td>HAT OPEN PEDAL CRASH RIDE</td><td>17</td><td>35</td><td>118</td></tr>
<tr><td>OTHER</td><td>TOML TOMH SHAKE CONGA BELL</td><td>18</td><td>36</td><td>119</td></tr></tbody></table><p>On top of the kit, which is left unchanged. Volume: 100 = as the kit. Decay and Tone: 64 = as the kit. These settings are not kept when switched off.</p><h3>Sound by sound</h3><table><thead>
<tr><th>Sound</th><th>Pad note</th><th>LEVEL</th><th>DECAY</th><th>TONE</th></tr></thead><tbody>
<tr><td>KICK</td><td>36</td><td>39</td><td>55</td><td>84</td></tr>
<tr><td>KICK2</td><td>37</td><td>40</td><td>56</td><td>85</td></tr>
<tr><td>SNARE</td><td>38</td><td>41</td><td>57</td><td>86</td></tr>
<tr><td>CLAP</td><td>39</td><td>42</td><td>58</td><td>87</td></tr>
<tr><td>HAT</td><td>40</td><td>43</td><td>59</td><td>88</td></tr>
<tr><td>OPEN</td><td>41</td><td>44</td><td>60</td><td>89</td></tr>
<tr><td>PEDAL</td><td>42</td><td>45</td><td>61</td><td>90</td></tr>
<tr><td>RIM</td><td>43</td><td>46</td><td>62</td><td>102</td></tr>
<tr><td>SNR2</td><td>44</td><td>47</td><td>63</td><td>103</td></tr>
<tr><td>TOML</td><td>45</td><td>48</td><td>77</td><td>104</td></tr>
<tr><td>TOMH</td><td>46</td><td>49</td><td>78</td><td>105</td></tr>
<tr><td>CRASH</td><td>47</td><td>50</td><td>79</td><td>106</td></tr>
<tr><td>RIDE</td><td>48</td><td>51</td><td>80</td><td>107</td></tr>
<tr><td>SHAKE</td><td>49</td><td>52</td><td>81</td><td>108</td></tr>
<tr><td>CONGA</td><td>50</td><td>53</td><td>82</td><td>109</td></tr>
<tr><td>BELL</td><td>51</td><td>54</td><td>83</td><td>110</td></tr></tbody></table><p>Here the kit is changed, and kept with the project. Notes 36 to 51: always on channel 14; on channels 4 and 10, with DR MAP on PADS (menu MIDI 2).</p>

<h2>The pads, channel 15</h2>
<table><thead>
<tr><th>Notes</th><th>Effect</th></tr></thead><tbody>
<tr><td>0 to 15</td><td>DUST’s clips 1 to 16</td></tr>
<tr><td>16 to 31</td><td>HALO’s clips 1 to 16</td></tr>
<tr><td>32 to 47</td><td>ACID’s clips 1 to 16</td></tr>
<tr><td>80 to 95</td><td>PULSE’s clips 1 to 16</td></tr>
<tr><td>96 to 111</td><td>scenes 1 to 16 (an empty scene is not launched)</td></tr>
<tr><td>112 to 119</td><td>the 8 chords of HALO’s scale, from the 1st degree to the octave (scale and chord type: SEL button); on OMNI: the BANK’s two progressions, A then B, 4 chords each</td></tr>
<tr><td>120 · 121</td><td>OMNI · SPLIT, HALO’s two keyboards, one at a time; the same pad again: off</td></tr>
<tr><td>122</td><td>HOLD: the chord (OMNI) or the bass (SPLIT) goes on</td></tr>
<tr><td>123 · 124</td><td>OMNI: MINOR · 7TH, while the pad is held; SPLIT: DROP · EPIC</td></tr>
<tr><td>125</td><td>OMNI: AUTO, the progression plays by itself; SPLIT: FOLLOW (OFF, SNAP, WHITE)</td></tr>
<tr><td>126 · 127</td><td>HALO’s ARP (on OMNI: HARP, the white keys’ arpeggiator) · ACID follows the chord or the bass</td></tr>
<tr><td>53 to 79</td><td>punch-ins, while the pad is held; how hard it is hit doses LP, HP, PHONE, CRUSH, ALIAS, ECHO, WOBBL, OCT+, FLANG and PAN, the others are always whole</td></tr></tbody></table><h3>The punch-ins, note by note</h3>53 · 1/4<br>54 · -LOW<br>55 · 1/8<br>56 · -MID<br>57 · 1/16<br>58 · -HIGH<br>59 · 1/32<br>60 · STUT<br>61 · RWND<br>62 · REV<br>63 · OCT+<br>64 · STOP<br>65 · HALF<br>66 · FLANG<br>67 · LP<br>68 · PAN<br>69 · HP<br>70 · FREEZ<br>71 · PHONE<br>72 · CRUSH<br>73 · 8T<br>74 · ALIAS<br>75 · MONO<br>76 · GATE<br>77 · ECHO<br>78 · FADE<br>79 · WOBBL<br>
