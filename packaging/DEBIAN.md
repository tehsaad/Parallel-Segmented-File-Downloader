# Getting Fetchly into Debian and Ubuntu

Goal: `sudo apt install fetchly` on Debian and Ubuntu, with no download from
GitHub. Ubuntu copies its packages from Debian, so one road leads to both.

## Where it stands

| Step | Status |
|---|---|
| Open-source licence (Apache-2.0), `LICENSE` and `NOTICE` | done |
| `debian/` source package: control, rules, copyright, changelog, watch | done |
| Builds against Debian's own Qt 6, libcurl and SQLite | done (Ubuntu 24.04 by hand; Debian unstable, Debian 13 and Ubuntu 24.04 in GitHub Actions) |
| Offline tests run inside the package build | done (unit tests, 168 engine checks, 53 download checks on 127.0.0.1) |
| lintian clean (no errors) | done |
| Manual pages, AppStream description, menu entry | done |
| ITP ("Intent To Package") bug filed | **to do** (you send the email below) |
| Upload to mentors.debian.net | to do |
| RFS ("Request For Sponsor") bug, a Debian Developer reviews | to do |
| In Debian unstable, then testing | waiting for the steps above |
| In Ubuntu | automatic: Ubuntu takes new Debian packages for its next release |

## 1. File the ITP

Send this from your own email to **submit@bugs.debian.org**. The first lines
of the body must stay exactly as they are; Debian's bug tracker reads them.

```text
Subject: ITP: fetchly -- download manager with parallel connections, pause and resume

Package: wnpp
Severity: wishlist
Owner: Saad Rizwan <tehsaad13453310@gmail.com>
X-Debbugs-Cc: debian-devel@lists.debian.org

* Package name    : fetchly
  Version         : 1.2
  Upstream Contact: Saad Rizwan <tehsaad13453310@gmail.com>
* URL             : https://github.com/tehsaad/Fetchly
* License         : Apache-2.0 (the bundled Playfair Display font: OFL-1.1)
  Programming Lang: C++
  Description     : download manager with parallel connections, pause and resume

Fetchly splits a file into parts, downloads them over several connections at
once with HTTP range requests and joins them into one file. Downloads survive
a pause, a crash or a power cut. It has a queue with priorities, retries,
a daily schedule, a speed limit, SHA-256 checks, HLS and DASH downloads, a
tray icon, a console version and a browser extension that hands browser
downloads to it. It uses Qt 6, libcurl and SQLite from Debian.

Why: Debian has command-line download accelerators (aria2, axel) but few
desktop download managers with browser integration. I am the upstream author
and will maintain the package. I am looking for a sponsor.
```

Debian answers with a bug number, for example #1100000. Put it in
`debian/changelog`:

```text
  * Initial release. (Closes: #1100000)
```

## 2. Upload to mentors.debian.net

You need a GPG key (`gpg --full-generate-key`) and an account on
https://mentors.debian.net with that key added. Then, from a clean checkout
of the tag:

```bash
sudo apt install devscripts dput-ng lintian
```

```bash
git archive --prefix=fetchly-1.2+ds/ v1.2 -- . ':!Docs' ':!Presentation' ':!marketing-assets' ':!debian' | gzip -n > ../fetchly_1.2+ds.orig.tar.gz
```

```bash
rm -rf Docs Presentation marketing-assets && dpkg-buildpackage -S -sa
```

```bash
dput mentors ../fetchly_1.2+ds-1_source.changes
```

## 3. Ask for a sponsor (RFS)

mentors.debian.net shows a ready RFS text on the package's page. Send it to
**submit@bugs.debian.org** (it goes to the `sponsorship-requests` list). A
Debian Developer reviews the package, may ask for changes, and uploads it.
It then waits in the NEW queue for the ftp-masters, usually some weeks.

## Faster for Ubuntu users: a PPA

While Debian reviews the package, the same `debian/` folder can go to a
Launchpad PPA, so Ubuntu users can already type:

```bash
sudo add-apt-repository ppa:tehsaad/fetchly
```

```bash
sudo apt install fetchly
```

For that: make a Launchpad account, add your GPG key, create the PPA
`fetchly`, set the changelog line to
`fetchly (1.2+ds-1~ppa1~noble1) noble; urgency=medium`, build the source
package as in step 2 and run `dput ppa:tehsaad/fetchly ../fetchly_*_source.changes`.

## Build it yourself

```bash
sudo apt build-dep ./
```

```bash
dpkg-buildpackage -us -uc -b
```

The GitHub workflow **Build Debian package** does all of this on every
release.
