# Making a release

Nothing of Yosegi is signed today. Windows shows "Unknown publisher" for it, and that is true: there is no certificate. This page says how a release is made now, and what changes once there is one.

## Every release

1. The version is set in `CMakeLists.txt`, once, and the commit has a green run of all CI jobs. The jobs `tests` and `upgrade` install, upgrade from a real earlier version, break off, sign and remove that very version on a computer that is thrown away.
2. `scripts\package.ps1` builds `YosegiSetup.exe`, `YosegiSetup.exe.sha256` and `YosegiSetup.provenance.json`. From the same programs it always makes the same file: the archive has a fixed order and fixed dates.
3. `scripts\verify.ps1 YosegiSetup.exe` checks all of it, see below. As long as there is no certificate it needs `-Unsigned`, and says for each program that it is not signed.
4. All three files go to the release on GitHub. The checksum is written into the text of the release as well, because a file beside another one can be replaced together with it.
5. `docs/sbom.cdx.json` is part of the source of that version and names every package, model and tool with its checksum.

**The programs are the same to the last bit as well**, in whatever folder and whenever they are built. The compiler leaves out dates and puts short names in the place of folders (`/experimental:deterministic` and `/pathmap`). CI builds everything twice, in two folders, and compares. What has to be the same is the version of the compiler and of the Windows SDK, and that JUCE is the pinned one. So whoever has those can build the commit from the provenance and compare the SHA-256 of `Yosegi.exe` with the one in there. A signature changes a program, so with a certificate this only works for what is under it.

## Where a release comes from

`YosegiSetup.provenance.json` says from which commit the installer was built, whether there were changes that are not in it, with which compiler, in which run on GitHub or by hand, and names every file in it with its size and SHA-256. It is not signed itself, so it is as trustworthy as the place where you found it. What it is good for is comparing.

`verify.ps1` fails on any of these:

- the checksum is not the one that was published (give it with `-Sha256` from the text of the release),
- the archive is damaged, or there is a file more, less or different than the provenance says,
- the build had changes that are in no commit,
- a script or list is not the one in the source around `verify.ps1`,
- something would be downloaded whose checksum is not in the list of parts, or the other way round,
- a signature is missing, broken, without a time, or made with a certificate that this computer does not trust. One that somebody made for themselves does not count as a signature.

CI tries it with a good installer, with one changed byte, with a changed checksum on top, with another installer in its place, and with a certificate made for the test.

GitHub can also sign such a statement itself ("artifact attestations"). That needs a workflow that builds the release and may write attestations, which is a decision for the owner of the repository. It is not set up.

## Updates of what Yosegi uses

- **Nothing is updated without being asked for.** Not Yosegi, not FFmpeg, not PyTorch.
- After the start, Yosegi says when the FFmpeg it uses has faults that are known. Once per version if it works in the cage, and every time if it does not, because then a prepared recording could do harm.
- The separation dialog says the same of PyTorch. It goes on working. The worst of the known faults are in reading models with `torch.load`, which Yosegi never does.
- "Set up extras" installs the versions that Yosegi is tested with, and puts the old ones back if that fails.
- Every Monday CI compares all versions with what is known about them (`scripts/lock.py --check`) and fails if there is something new. Then somebody decides, moves the version, runs all tests and makes a release.

## Upgrading Yosegi

The installer keeps the version before until all of the new one is in its place, and goes back to it if anything fails. If it is ended by force, Yosegi can still be started, and the next run of either installer puts everything right. CI does that thirty times at random moments. Projects, recordings and everything in `%USERPROFILE%\.yosegi` are not touched, by upgrading or by removing. An older version can be installed over a newer one. Preferences that it does not know stay as they are.

## Getting a certificate

A certificate says who publishes a program, so only that person or company can get it. Nobody can do it for them.

| Kind | Where the key is | Good to know |
| --- | --- | --- |
| Azure Artifact Signing (formerly Trusted Signing) | In the service | Billed by the month. For companies, and for single people in some countries only. `signtool` uses it through a library (`/dlib`) and not through a thumbprint, so the one line that calls it in `sign.ps1` changes. |
| OV certificate | On a token or in a cloud service of the seller. Since June 2023 a file is no longer allowed. | Windows warns until enough people have started the program. |
| EV certificate | The same | More checks and more money. It no longer gets rid of the warning at once. |
| SignPath Foundation | In the service | Free for open source projects that it accepts. It signs what its own build makes. |

These conditions change, so look at them again before you pay.

## Signing

With the certificate in the store of the user (the software of the token puts it there):

```powershell
$env:YOSEGI_SIGN_THUMBPRINT = 'the forty digits from certmgr'
powershell -ExecutionPolicy Bypass -File scripts\package.ps1
```

`package.ps1` signs in this order, because each step is part of the next:

1. `Yosegi.exe` and `Remove Yosegi.exe`, before they are packed,
2. `YosegiSetup.exe`, after the archive has been put behind it.

`scripts\sign.ps1` uses SHA-256, adds the time from a public server, so that signatures outlive the certificate, and lets `signtool` check the result. Without a thumbprint it signs nothing and says so. It never asks for a password and never reads one.

The installer takes its archive from in front of the signature. CI tests that with a certificate that it makes for the test, that nobody trusts, and that goes away with the computer.

Check a release before it is published:

```powershell
Get-AuthenticodeSignature YosegiSetup.exe | Format-List Status, SignerCertificate, TimeStamperCertificate
```

`Status` has to be `Valid`, on a computer that is not the one that signed.

## Signing in CI

Not set up. When it is, the certificate must not be reachable from an ordinary run:

- a job of its own, for tags only, with an environment on GitHub that somebody has to approve,
- a login without a password (OpenID Connect) for the service that holds the key, and never a certificate as a secret,
- the job signs what the tested job has built, and builds nothing itself.
