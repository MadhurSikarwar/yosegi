# The fourth pass

**This is a running log while the pass is going on.** It began at commit `da66d6c3` of `main`. The passes before are in [HARDENING.md](HARDENING.md), [HARDENING-2.md](HARDENING-2.md) and [HARDENING-3.md](HARDENING-3.md).

**Reproduced** means that the version before did it in a test. **Read** means that the source shows it. **Suspected** means that nobody has seen it. Each point has one of these classes: FIXED, VERIFIED, PARTIALLY FIXED, NOT REPRODUCIBLE, BLOCKED, REQUIRES MANUAL TESTING, DEFERRED WITH JUSTIFICATION.

## Log

| | Point | Class | Commit | How it is known | Tests |
|---|---|---|---|---|---|
| 0.1 | CI on `main` was red: the test with two programs that save one file counted saves in a fixed time, and GitHub's computer managed 5 where more than 5 were wanted | FIXED | `5a36493` | The run of `bb5b43b` | `processes: somebody else who saves the same file`, `processes: drives of other kinds`. Both sides now go on until each has saved a fixed number of times |
| 1.1 | **The only surviving version of a project could be deleted.** When a save had been broken off between its two renames and the version aside could not get its name back, the next save ignored that and deleted it, because a renamed file keeps its age and so looked older than an hour | FIXED | `2733c91` | Reproduced | `recovery: a version that cannot be put back is not thrown away` |
| 1.2 | Of several versions that lay aside one was brought back and the others were deleted without a word | FIXED | `2733c91` | Reproduced | `recovery: of several versions that lie aside none is lost` |
| 1.3 | A version that lay aside while the project was there was deleted, although the backup was an older one | FIXED | `2733c91` | Reproduced | `recovery: a version beside a project that is there is kept` |
| 1.4 | When the backup could not be made, the version before was lost, in every way tried | FIXED | `2733c91` | Reproduced, six cases of six | `recovery: a backup that cannot be made costs no version`, `files: saving leaves a whole file, whatever happens` |
| 1.5 | When the old version could not get its name back, the message said that what was saved before is unchanged. It lay under another name that nobody was told | FIXED | `2733c91` | Read | `saving` in the window tests |
| 1.6 | A recovery copy that nobody had looked at was written over when it could not be put aside | FIXED | `2733c91` | Read | Not tested by itself |
| 6.1 | A set of stems counted as in use, and stayed damaged in the cache, when something else had one of its files open for a moment | FIXED | `2733c91` | Failed in 2 of 4 runs of the test that was there | `cache: everything is looked through, and what can be is mended` |

## What ran before anything was changed

The version of `main` with only point 0.1 in it, on the development computer: 189 of 190 engine tests. The one that failed is 6.1.
