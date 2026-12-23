# Luma: a short guide

## The first five minutes

1. Open Luma on a MIDI track. Click the name of the preset at the top and pick one; the arrows next to it go to the next and the previous one.
2. Play. The eight **macros** at the bottom are what the author of the preset thought you would want to turn.
3. Take the tab **LFO 1** at the bottom, drag it onto any control, let go. The control now moves, and a band on its rim shows how far.
4. Something wrong? **Ctrl+Z** undoes anything: a drawing, a preset, a modulation.

## Controls

| Gesture | Effect |
|---|---|
| Drag up or down | Changes the value. With Shift: fine |
| Double-click | Types a value, with its unit: `440 Hz`, `1/8`, `-6 dB`, `A3` |
| Ctrl/Cmd + click | Usual value |
| Wheel | One step at a time (can be turned off or inverted in the preferences) |
| Drag a modulator onto a control | Modulates it |
| Drag the band on its rim | Depth of the modulation. With Alt: one way or both ways |
| Right click | Its modulations, MIDI assignment |
| Tab, arrows, Enter | The same with the keyboard |

The arc of a knob shows its value: from the left end, or from the top when it can go both ways. The white dot is where the value really is, now, with its modulations. What is switched off turns grey.

## Osc: the sources

Click the header of an oscillator to give it room. Its **type** is chosen next to its name:

- **Wavetable.** Pos goes through the images of the table. Edit opens the editor. Drop an audio file on the display to make a table of it.
- **Sample.** Drop a recording. Loops, slices and pitch are under its waveform, where the markers can be dragged. Slices can be played one per key.
- **Multisample.** Opens an SFZ instrument.
- **Granular.** Density grains at once, each Length long, taken around the place that is playing. Speed at zero freezes it.
- **Spectral.** Time and pitch are independent. Formant moves the timbre without the note.

**Unison** stacks up to sixteen voices. **Warp 1 and 2** bend the wave; those of the *FM* family take another oscillator, the sub, the noise or a filter as their source. The coloured line shows which filter each source goes through.

## Filters

Two filters, in parallel or one into the other. Drag the curve itself: sideways is the cutoff, up is the resonance. The type *Drawn* opens an editor with four filters at the corners of a square, and X and Y to go from one to the other.

## Movement

- **Envelope 1** is always the volume. The others are free.
- **LFOs** are drawn: double-click adds or removes a point, the small rings bend a segment. *Envelope* plays the shape once per note. *Path*, *Lorenz*, *Rossler* and *Sample & Hold* are other types; the first three also give a second value, Y.
- **Matrix** lists every modulation. Each line has a curve and a second source that multiplies it: vibrato that waits for the mod wheel is *LFO → tuning*, with *Mod Wheel* as second source.

## Mix and FX

By default everything goes to the main rack. In Mix, each source may go to another bus with its own rack, or straight to the direct output. In FX, drag a module to change the order. *Low / High*, *Low / Mid / High* and *Mid / Side* split the sound in lanes, each with its own effects.

## Arp and Clip

Twelve arpeggios and twelve clips. An octave of the keyboard can be reserved to choose among them while you play. In an arpeggio whose shape is *Pattern*, each step chooses a note of your chord. Bank holds twenty ready-made patterns. A clip is drawn, recorded, or dropped as a MIDI file; with *Played by Notes*, one key plays the whole clip in its own key. To send the notes to another track, set *MIDI output* on the Clip page, then choose Luma as the MIDI input of that track, if your host allows it.

## Global

- **MPE**: each note has its own bend, pressure and vertical axis (*MPE X*, *Y* and *Z* in the matrix). Bend must match your controller: 48 semitones for most of them. Most controllers say by themselves how many channels they use, and the switch follows. Your music software must pass the channels through:
  (tried with Nova and with the test hosts of this project; the lines below follow the documentation of each program and have not been tried)
  - *Bitwig Studio*: the plug-in is recognised, or tick *Use MPE* in the device.
  - *Ableton Live 11 or later*: right-click the title of the device, *Enable MPE Mode*.
  - *Cubase, Nuendo*: Note Expression is sent as MIDI channels; set the input of the track to *MPE input*, or *Any* channel.
  - *REAPER*: nothing to set, the track must receive *All channels*.
  - Others: the track must receive all sixteen channels, on one instrument.
- **Tuning**: loads a Scala scale and its keyboard mapping. It belongs to the project: changing the preset does not change it. If a program shares its tuning with MTS-ESP, Luma follows it.
- **Preferences**: size of the window, tooltips, wheel, animations, folder of your sounds. The same for every instance.
- **Oversampling**: 2x is right for almost everything. A higher quality can be chosen for exports only.

## Your files

Presets, tables, samples, shapes and tunings are ordinary files, in the folder shown in the preferences: `Documents\Luma` on Windows, `Music/Luma` on macOS, `~/.local/share/luma` on Linux. A preset (`.luma`) contains what it needs, except recordings that come from that folder, which are referred to by name; *Content inside*, when you save, puts them in.

The button on the right of the header keeps the last minute of what you played. Drag it into your song.
