# Windows code signing (SignPath)

Without a signature, Windows shows "Windows protected your PC" when someone
runs the Fetchly installer. **SignPath Foundation** gives open-source projects
a code-signing certificate for free, and the GitHub workflow is ready to use it.

## Where it stands

| Step | Status |
|---|---|
| Open-source licence (Apache-2.0) | done |
| Code signing policy in the README | done |
| Product name, version and copyright inside every `.exe` (`packaging/windows/version.rc.in`) | done |
| Signing step in `.github/workflows/build-windows.yml` | done, switched off until SignPath is set up |
| What to sign (`packaging/windows/signpath-artifact-configuration.xml`) | done |
| Apply to SignPath Foundation | **to do** (you) |
| SignPath project, token, GitHub settings | to do, after approval |

## 1. Apply

Apply on **https://signpath.org** (Apply / "Get free code signing"). What they
check, and where Fetchly meets it:

* an OSI-approved licence: Apache-2.0, in `LICENSE`;
* the project is maintained and has released before: v1.0 and v1.1;
* a code signing policy on the project page: the README section
  "Code signing policy";
* the files are built from this repository's source in GitHub Actions:
  `build-windows.yml`;
* every program says what it is (product name and version): `version.rc.in`;
* two-factor sign-in on GitHub and SignPath for everyone who can approve.

## 2. Set up SignPath (after approval)

On https://app.signpath.io, in the organization SignPath gives you:

1. **Project** with the slug `fetchly`, linked to the repository
   `tehsaad/Fetchly`, with **GitHub.com** as its trusted build system.
2. **Artifact configuration**: paste
   `packaging/windows/signpath-artifact-configuration.xml` and make it the
   default. It signs the installer and the three programs in the portable zip,
   and only if their product name is "Fetchly". SignPath Foundation also wants
   the product version checked: add that restriction in SignPath's editor as
   its documentation shows (every file in a build carries the same version,
   for 1.2 it is `1.2`, numeric `1.2.0.0`). SignPath checks the file when you
   save it.
3. **Signing policy** `release-signing` (SignPath Foundation usually makes it).
   You are its approver.
4. A **CI user** that may submit to that policy, and an **API token** for it.

## 3. Tell GitHub

Repository **Settings → Secrets and variables → Actions**:

| Kind | Name | Value |
|---|---|---|
| Secret | `SIGNPATH_API_TOKEN` | the CI user's API token |
| Variable | `SIGNPATH_ORGANIZATION_ID` | your organization ID (SignPath → Organization settings) |
| Variable (only if different) | `SIGNPATH_PROJECT_SLUG` | default `fetchly` |
| Variable (only if different) | `SIGNPATH_SIGNING_POLICY_SLUG` | default `release-signing` |

## 4. Each release

1. Push the version tag (`git tag v1.2` and `git push origin v1.2`), or make
   the release on GitHub.
2. The Windows build sends the installer and the zip to SignPath, and
   SignPath emails you.
3. Approve the request on app.signpath.io within an hour.
4. The build checks that every file is signed, then puts the signed files on
   the GitHub Release.

Pushes to the `Release` branch are not signed: they are test builds.
