# Making a release

Nothing of Yosegi is signed today. Windows shows "Unknown publisher" for it, and that is true: there is no certificate. This page says how a release is made now, and what changes once there is one.

## Every release

1. The version is set in `CMakeLists.txt`, once, and in `docs/sbom.cdx.json` (`scripts/lock.py`). `docs/releases/VERSION.md` says what is new. It becomes the text of the release.
2. The commit is on `main`, and all jobs of CI have passed for that very commit. The jobs `tests` and `upgrade` install, upgrade from a real earlier version, break off, sign and remove it on a computer that is thrown away.
3. The owner makes a tag, `v` and the version, on that commit and pushes it. That starts the workflow [release.yml](../.github/workflows/release.yml).
4. The workflow puts everything into a **draft**, which nobody else sees. The owner looks at it and publishes it, or throws it away. If there is a draft or a release for that tag already, the workflow stops before it makes a second one. The download buttons in the README [come by themselves](#the-buttons-in-the-readme) once it is published. Whether the installer is signed stands at the top of the text, and only what the workflow has really done decides about that.

What the workflow does, in jobs of their own:

| Job | What | What it may do |
| --- | --- | --- |
| `ready` | Stops when the tag is not the version, the commit is not on `main`, CI has not passed for it, the text of the release is missing or names no limitations, a part or its licence is not listed, or there is no `LICENSE` | Read |
| `build` | Builds the programs | Read. It cannot sign or publish |
| `package` | Packs what was built and builds nothing itself. Signs, if a service is set up. Runs `verify.ps1`. Has GitHub attest which commit and run the file comes from, and what is in it | Ask GitHub for its word on which run this is. Waits for the owner if the environment `release` asks for that |
| `linux`, `linux-word` | Build and try the two packages for Linux as for every push (`linux.yml`), without the right to sign or publish. Then compare the checksums, put the source of FFmpeg beside them (`ffmpeg-sources.tar`, which the GPL asks for), sign if there is a key, and have GitHub attest where they come from | Read, and the same as `package` |
| `tried` | Takes the finished files to a computer that has never seen them, checks and installs them, starts Yosegi without FFmpeg, has it installed, starts Yosegi again, and removes it. Then once without a connection, and once with the buttons of the real window, from **Install** to **Open Yosegi**, with separating songs and two of its models ticked, and separates one with what was installed (`tests/separation.ps1`). Windows keeps an old certificate there and lacks another, as computers of people do. Then it looks that a second run finds all of it, and that a good FFmpeg of somebody else is used. Then once more without a window while one of two models cannot be reached, and in the end removes it with all that was downloaded (`tests/released.ps1`) | Read |
| `buttons` | Looks that each download button of the README has its file, under exactly that name and with a checksum that fits (`scripts/downloads.py files`). Keeps what the README will look like as `readme-preview` | Read |
| `draft` | Compares the checksum once more and makes the draft, with the checksum in its text. Then looks that GitHub has taken the files under the same names and in full | Write releases |

The files of a release: `YosegiSetup.exe`, its `.sha256`, its `.provenance.json`, `Yosegi-Linux.deb` and `Yosegi-Linux.AppImage` with theirs, `ffmpeg-sources.tar`, `sbom.cdx.json` with every part, `THIRD-PARTY.md`, which says what each part is and under which terms, `LICENCES.txt` with the texts, and `LICENSE`, the licence of Yosegi itself. `scripts/licences.py` writes `LICENCES.txt` from the sources, and the installer puts both beside the program.

**A key for Linux.** Packages for Linux are signed with GPG, so that people can see who made them. The owner makes a key once, on their own computer, and keeps a copy of it in a safe place:

```bash
gpg --quick-generate-key "Madhur Sikarwar (Yosegi)" ed25519 sign 3y
gpg --armor --export-secret-keys "Yosegi"      # the secret YOSEGI_GPG_KEY, in the environment "release" on GitHub, and nowhere else
gpg --armor --export "Yosegi" > yosegi.asc     # for everybody, into the repository
```

`scripts/sign-linux.sh` does the rest. Without a key nothing is signed, and the text of the release says so. The workflow tries the way itself each time with a key that it throws away.

**Files for reading a crash** (`symbols-Windows`, `symbols-Linux`) are kept for 90 days with the run, and are in no package. For a release that people have, download them once and keep them.

**It is tried out before it is needed.** When one of its own files changes on a branch `hardening-*` or `release-*`, or when it is started by hand, everything runs but signing, attesting and the draft. Those need a tag. Attesting and the draft have run for `v0.1.0`. Signing has never run, because it needs a service as well.

Without GitHub it goes like this: `scripts\package.ps1` builds `YosegiSetup.exe`, `YosegiSetup.exe.sha256` and `YosegiSetup.provenance.json`. From the same programs it always makes the same file: the archive has a fixed order and fixed dates. `scripts\verify.ps1 YosegiSetup.exe` checks all of it, see below. As long as there is no certificate it needs `-Unsigned`, and says for each program that it is not signed.

**The programs are the same to the last bit as well**, in whatever folder and whenever they are built. The compiler leaves out dates and puts short names in the place of folders (`/experimental:deterministic` and `/pathmap`). CI builds everything twice, in two folders, and compares. What has to be the same is the version of the compiler and of the Windows SDK, and that JUCE is the pinned one. So whoever has those can build the commit from the provenance and compare the SHA-256 of `Yosegi.exe` with the one in there. A signature changes a program, so with a certificate this only works for what is under it.

## The buttons in the README

Nobody but the owner can download from a draft. So the README on `main` has no buttons before a release is published, and says that instead. `scripts/downloads.py` writes that part of the README, between two marks, and nobody changes it by hand.

| When | What happens |
| --- | --- |
| A rehearsal or a tag | The job `buttons` compares the names. `readme-preview` in the run shows the README with its buttons. **Nothing changes on `main`** |
| The owner publishes the release | [downloads.yml](../.github/workflows/downloads.yml) downloads each file without being logged in, compares size and SHA-256, and only then puts the buttons on `main`, some minutes later. One commit under the name of the owner, which changes the README and nothing else (`scripts/show-downloads.sh`) |
| A file cannot be downloaded, or is not the one that its checksum names | The README stays as it is, and the workflow fails |
| A release has no file for a system | There is no button for it |
| The release is withdrawn or deleted | The buttons go, or lead to the newest one that is left |
| Every day, and when the README changes on `main` | Everything is downloaded and compared once more. If something is no longer as the README says, the workflow fails |
| Every push | The part is what the script writes, and no other page links to a file of a release or to the source as an archive |

- After publishing, `main` is one commit further than on your computer: `git pull` before you go on. That commit starts no other checks, because GitHub starts none for what a workflow pushes. It changes nothing that is built: the copy of the README in the packages has no buttons.
- If the buttons do not come, open the workflow **Downloads** and choose **Run workflow**. It does the same.
- GitHub takes the workflow from the commit of the tag. A version that must not be offered any more, for example because of a fault in its installer, goes into `WITHDRAWN` in the script.
- **What was seen:** 0.1.0 was published on 31 December 2026, and the buttons came by themselves. **What was not:** that they go when a release is withdrawn. That was only tried with a small GitHub and a repository that are made up (`tests/helper/test_downloads.py`).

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

GitHub signs such a statement as well ("artifact attestation"), with a key that lives for some minutes and an entry in a public list. The release workflow asks for two: where the installer comes from, and what is in it. Anybody can check them:

```powershell
gh attestation verify YosegiSetup.exe --repo MadhurSikarwar/yosegi
```

## Updates of what Yosegi uses

- **Nothing is updated without being asked for.** Not Yosegi, not FFmpeg, not PyTorch.
- After the start, Yosegi says when the FFmpeg it uses has faults that are known. Once per version if it works in the cage, and every time if it does not, because then a prepared recording could do harm.
- The separation dialog says the same of PyTorch. It goes on working. The worst of the known faults are in reading models with `torch.load`. Yosegi uses that for the files of SCNet and the RoFormers only in the way that takes nothing but numbers, and only after the checksum was right.
- "Set up extras" installs the versions that Yosegi is tested with, and puts the old ones back if that fails.
- Every Monday CI compares all versions with what is known about them (`scripts/lock.py --check`) and fails if there is something new. Then somebody decides, moves the version, runs all tests and makes a release.

## Upgrading Yosegi

The installer keeps the version before until all of the new one is in its place, and goes back to it if anything fails. If it is ended by force, Yosegi can still be started, and the next run of either installer puts everything right. CI does that thirty times at random moments. Projects, recordings and everything in `%USERPROFILE%\.yosegi` are not touched, by upgrading or by removing. An older version can be installed over a newer one. Preferences that it does not know stay as they are.

## A checksum is not a signature

| | It shows | It does not show |
| --- | --- | --- |
| SHA-256 in the text of the release | The file is the one that was put there, whole and unchanged | Who put it there. Whoever can change the page can change both |
| GitHub's attestation | Which commit and which run of this repository made the file | That a person stands behind it, or that Windows should trust it |
| A signature with a certificate | Who published it, checked by a company that Windows trusts, and that nothing was changed since | That the program is free of faults |

Without a certificate a release has the first two. So the text of the release says that it is not signed, and that nobody has to switch off Windows Defender or anything else for it.

## Getting a certificate

A certificate says who publishes a program, so only that person or company can get it. Nobody can do it for them.

| Kind | Where the key is | Good to know |
| --- | --- | --- |
| Azure Artifact Signing (formerly Trusted Signing) | In the service | Billed by the month. For companies in the USA, Canada, the EU and the UK, and for single people in the USA and Canada only (as of December 2026, [Microsoft](https://learn.microsoft.com/windows/msix/package/signing-package-overview)). `sign.ps1` and the release workflow know it. |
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

## Signing in the release workflow

It signs nothing until these are set on GitHub, under Settings, Secrets and variables, Actions, **Variables**. None of them is a secret:

| Variable | What |
| --- | --- |
| `YOSEGI_SIGN_ACCOUNT`, `YOSEGI_SIGN_PROFILE`, `YOSEGI_SIGN_ENDPOINT` | The account, the certificate profile and the address of Azure Artifact Signing. The first one switches signing on |
| `AZURE_CLIENT_ID`, `AZURE_TENANT_ID`, `AZURE_SUBSCRIPTION_ID` | Who logs in. In Azure, this application gets the role "Artifact Signing Certificate Profile Signer", and a federated credential for this repository and the environment `release`. So there is no password anywhere |
| `YOSEGI_SIGN_CLIENT_VERSION`, `YOSEGI_SIGN_CLIENT_SHA256` | Version and SHA-256 of the package `Microsoft.ArtifactSigning.Client` on nuget.org. Look at it once and write its checksum down |

And under Settings, Environments, `release`: **required reviewers**, so that every release waits for a click, and only tags `v*` as deployment branches and tags.

**This has not been tried, because there is no such account.** With another kind of certificate the key sits on a token or in a service of its seller. Then sign on the computer that has it, with `YOSEGI_SIGN_THUMBPRINT`, and put the three files into the draft in the place of the unsigned ones. The attestation is about the unsigned file then, so say so.
