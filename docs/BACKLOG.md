# After the first version

None of this stands in the way of v0.1.0. After the release, work follows what people report: faults that can be repeated, plugins and sound cards that do not work, measurements from real projects, and security updates of the parts. There will be no more general reviews without a reason.

| Version | What for |
|---|---|
| 0.1.x | Corrections, and plugins and hardware that people report |
| 0.2.0 | How people really work: what they ask for most |
| Later | Decided by use |

What is known already. The first ones matter most.

| | What | Why |
|---|---|---|
| 1 | Sign the installer | Windows warns of it until then. The workflow is ready, and needs an account or a certificate |
| 2 | Try plugins that people buy, and make a process for each the usual way if they behave | Crashes would be contained for everybody |
| 3 | Work through [MANUAL-TESTS.md](MANUAL-TESTS.md) with several sound cards, ASIO and Bluetooth among them | Only imitated so far |
| 4 | Ask when a video with an offset is imported, instead of only saying so | Nobody should have to know the setting |
| 5 | Name gaps in the sound of a video as well, when they are closed | Only a late beginning is noticed now |
| 6 | Stretching: the last tenths of the loudness for voices and gliding basses | Up to 0.9 LU |
| 7 | Paths with more than 259 letters | Windows needs to be asked in another way for each file |
| 8 | Waveforms with 16 bits instead of 32 | Half of the memory for very long sessions |
| 9 | Blocks of 32 samples at 192 kHz with plugins outside | A tenth of them comes too late |
| 10 | Read the code again, one file at a time, and take long lines apart where something is changed anyway | It is dense, which makes it hard for others to help |
