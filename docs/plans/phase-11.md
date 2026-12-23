# Phase 11 : arpégiateur, clips, zones

Sections 7.17, 7.18, la fin de 7.16 (zones, transposition, gamme, swing), 7.14 (swing des LFO) et 8.1 (panneaux ARP et CLIP). Critère : placement exact à l'échantillon, y compris quand le DAW boucle, saute ou change de tempo.

1. **Partition** (`core/Score`) : motifs, clips et automations, sans JUCE, publiés d'un bloc au thread audio.
2. **Lecteur** (`engine/Player`) : entre le clavier et les voix. Le temps vient du morceau quand il joue, sinon d'une horloge propre. Tout est placé en noires, puis en échantillons.
3. **Arpégiateur** : toutes les formes, motif personnel, banque de 12 emplacements, sortie MIDI.
4. **Clips** : banque de 12, départ calé, boucle, une fois, tranches, automations, enregistrement, fichiers MIDI.
5. **Zones, gamme, transposition, swing général**, suivi du swing par les LFO.
6. **Interface** : panneaux ARP et CLIP, glisser de fichiers MIDI dans les deux sens, enregistrement découpé en tranches transformé en clip.
7. **Mesures** : `arp_timing`, `sequence_jumps`, `sequence_blocks`, `sequence_fuzz`. **Nova N11**, et le même scénario dans un autre hôte.
