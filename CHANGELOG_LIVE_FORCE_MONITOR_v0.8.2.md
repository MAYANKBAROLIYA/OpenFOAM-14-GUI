# v0.8.2 — Live force monitor

- Corrected Foundation 14 forces.dat parsing for the default 13-column format.
- Added the 19-column format used when porous force/moment contributions are emitted.
- Retained legacy 7/10/16/22-column compatibility.
- Kept completed force samples available when the final appended record is incomplete.
- Confirmed that dimensional force tables are reread and published through the same 2-second live monitor cycle as coefficient histories.
- Added a regression test that appends a new force timestep and verifies the next scan updates total Fx/Fy/Fz.
- Added source-contract coverage for the live polling/publish path.
- Existing v0.8.1 streamline/vector and force calculation changes are preserved in this full-source update.
