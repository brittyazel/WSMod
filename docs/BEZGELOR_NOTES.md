# WildStar client: what it expects from a private server

Notes for the Bezgelor team, from reverse engineering the WildStar client (`WildStar64.exe`, build 16042) while building
WSMod, a `version.dll` proxy that lets the client run against a private server under Wine.

Every claim below is marked **verified** (observed in a running client, a log, or a packet-level request) or
**inferred** (read from the decompiled code but not yet seen happening). Where the client's behaviour decides what the
server must do, the exact client code path is named by its address (RVA = address minus `0x140000000`) so you can check
it yourself.

Contents

1. [Summary](#1-summary)
2. [How we got here: the exit hang](#2-how-we-got-here-the-exit-hang)
3. [The client's command line](#3-the-clients-command-line)
4. [Where the client gets its web addresses](#4-where-the-client-gets-its-web-addresses)
5. [Store banners: `data.json` and `uploads/`](#5-store-banners-datajson-and-uploads)
6. [Crash reports: `errors.php`](#6-crash-reports-errorsphp)
7. [Shop and sign-in links](#7-shop-and-sign-in-links)
8. [What the loader does to redirect all of this](#8-what-the-loader-does-to-redirect-all-of-this)
9. [Decisions we need from you](#9-decisions-we-need-from-you)
10. [Reproducing and testing](#10-reproducing-and-testing)

---

## 1. Summary

- The client hardcodes the addresses of NCSoft's old services. Most are **not on the command line**: they live in a
  data table inside the game files (`DB\RealmDataCenter.tbl`) and in the executable itself. The documented launch
  arguments (`/auth`, `/authNc`, `/patcher`, `/realmDataCenterId`) are necessary but not sufficient.
- **The one that actually breaks the game is the store banner host**, `http://static.wildstar-online.com/banners/`. Its DNS
  name no longer resolves (public resolvers answer SERVFAIL; the system resolver takes about 60 seconds to give up). The
  client waits for that request with no time limit, so **quitting the game freezes it for one to two minutes**. This
  happens on the login screen, whichever server you play on (**verified**).
- The fix that needs no workaround on the client is to serve the two things the client asks for, on a host you control:
  - `GET/HEAD <base>/data.json`: the store banner list (section 5). An empty JSON array, `[]`, is enough to start.
  - `POST <crash url>`: a crash report (section 6). Any 2xx answer is enough.
- We have redirected the client with the loader so that everything points at `bezgelor.com`. **The addresses below
  marked "placeholder" are ours, not yours.** Please tell us the real ones (section 9).

---

## 2. How we got here: the exit hang

**Symptom (verified):** closing WildStar under Wine froze the window for 1 to 2 minutes, then the game closed on its own.

**Cause (verified, five stack dumps plus A/B tests):**

1. On the login screen the client requests the store banner list. The URL comes from the table row selected by
   `/realmDataCenterId` (section 4), is `http://static.wildstar-online.com/banners/` for row 9, and gets `data.json`
   appended. The request is a WinHTTP **HEAD** to `static.wildstar-online.com:80`.
2. That DNS name is dead. The worker thread sits in `WaitForSingleObject(event, INFINITE)` (function at RVA `0x1c39a0`) until
   the WinHTTP status callback (RVA `0x1c3fb0`) fires.
3. On quit the main thread joins the "Asset Download" job that owns that request, so the game cannot exit until the
   DNS lookup finally fails. The game then recovers by itself.

**Confirmed by experiment:**

| Test | Result |
|---|---|
| WinHTTP calls given a 10 second limit | 3 clean quits in a row |
| Same limit set to 600 seconds | the hang came back |
| Only the banner host rewritten to `bezgelor.com` | `HEAD /banners/data.json` reaches your server, and the game quits in about 6 seconds instead of 1 to 2 minutes. The remaining 6 second pause is a separate delay we have not explained |
| Every URL rewritten to `bezgelor.com` (banner, crash, auth, gateway, patcher, shop and sign-in links; the `url_mapper` defaults) | the game closes instantly, with no delay |
| `/realmDataCenterId 6` (its row has no banner host) | no banner request at all |

The two `bezgelor.com` rows together suggest the leftover 6 second pause comes from one of the other dead hosts, not from the banner request. We
have not found which one.

Your server answers `https://bezgelor.com/banners/data.json` with a 404 (HTML body) today. The client treats that as a
failed fetch and carries on, so a 404 is harmless. The point of this document is to make the real thing work.

---

## 3. The client's command line

The Linux instructions you document pass this line:

```
WildStar64.exe /auth bezgelor.com /authNc bezgelor.com /lang en /patcher bezgelor.com /SettingsKey WildStar /realmDataCenterId 9
```

What we found, by launching with each combination (all **verified**):

| Fact | Evidence |
|---|---|
| The command line must **start with the first argument, not the program name**. | Started the normal Windows way (`"C:\...\WildStar64.exe" /auth ...`), the client falls into old-launcher mode and exits. WSMod removes the program name from what the game sees. |
| **`/auth <host>` is required, and must be first and non-empty.** | With `/auth ""` or without `/auth`, the client exits before it reads any data table. |
| **`/authNc <host>` is required to log in**, but not to start. | With only `/auth`, the client starts and shows "cannot connect to NCSOFT login services" on the login screen. Adding `/authNc bezgelor.com` fixes it. The empty default does not fall back to the table's value. |
| **`/patcher` is not required on the command line** if the client's built-in default is changed. | The default is `wildstar.patcher.ncsoft.com`, hardcoded at RVA `0x9f57a8`. With that string redirected in memory, the client logs in without `/patcher`. We have not observed the client contact the patcher host during play. |
| **`/realmDataCenterId` must name an existing row**. It defaults to `0`, which has none. | Row 9 is what your docs use; it is NCSoft's North America live row. Why your docs chose 9 is the one thing we could not confirm. |
| `/lang` and `/SettingsKey` | Accepted. `/lang` picks the language of banner text (section 5). |

Other arguments the client reads (from the decompiled argument parser; **inferred**, not all tested): `authNc`,
`patcher`, `realmDataCenterId`, `ncAppGroupCode`, `ncProgramId`, `account`, `password`, `authtoken`, `steam`,
`processor`, `Lang`, `dx11`, `dx9ex`, `dx9legacy`, `dx9`, `AMDDynamicTextures`, `AMDOcclusionPredicates`,
`WaitForVBlank`, `gmode`, `amode`, `NoSound`, `Console`, `fulldump`, and log options (`logDir`, `logFile`,
`logFileName`, `logFacility`, `logNoFacility`, `logDefaultLevel`, `logTimestamp`, `logNoTimestamp`, `logFlush`,
`logNoFlush`, `logNoFile`, `errDir`). A switch begins with `/`, `-`, or an en or em dash.
**None of them sets the banner, crash, shop or sign-in addresses**, which is why a launch line alone cannot move them.

---

## 4. Where the client gets its web addresses

### 4.1 The `RealmDataCenter` table

`DB\RealmDataCenter.tbl` (archive `ClientData`) has one row per environment. `/realmDataCenterId` selects the row.
The row layout (each text column is a 64-bit pointer to UTF-16 text; rows are 0x60 bytes apart):

| Offset | Column | Row 9 (NA live) value |
|---|---|---|
| `+0x18` | `authServer` | `auth.na.wildstar-online.com` |
| `+0x20` | `ncClientAuthServer` | `cligate.ncsoft.com` |
| `+0x28` | `ncRedirectUrlTemplate` | `https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fshop.wildstar-online.com%2Fproduct%2Fprotobucks` |
| `+0x30` | `ncRedirectUrlTemplateSignature` | `https://shop.wildstar-online.com/product/signatureMembership` |
| `+0x38` | `ncAppGroupCode` | `wildstar` |
| `+0x40` | `ncProgramAuth` | (number) |
| `+0x48` | `steamSignatureUrlTemplate` | `https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fpurchase.ncsoft.com%2Fsteam%2Fsubscription%3FsteamId%3D{STEAMID}%26game%3Dwildstar` |
| `+0x50` | `steamNCoinUrlTemplate` | `https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fpurchase.ncsoft.com%2Fsteam%2Fprotobucks%3FsteamId%3D{STEAMID}%26game%3Dwildstar` |
| `+0x58` | `storeBannerDataUrlTemplate` | `http://static.wildstar-online.com/banners/` |

The column names are in the table header (**verified**); the offsets and values are what the running client loads (**verified**, logged
at startup). Despite its name, `storeBannerDataUrlTemplate` is **not** a template: the client appends `data.json` to it
unchanged (`"%s%s"`, function at RVA `0x44e4b0`). It must end in `/`.

All rows (**verified from the table**; every other column is the same shape as row 9 above):

| ID | Name in table | `authServer` | `storeBannerDataUrlTemplate` |
|---|---|---|---|
| 1 | Development | `c1wsddcd01v.carbine.ncwest.ncsoft.corp` | `http://static.dev.wildstar-online.com/banners/` |
| 3 | Staging | `c1wssdcd01v.carbine.ncwest.ncsoft.corp` | `http://static.qa.wildstar-online.com/banners/` |
| 6 | Local Demo | `localhost` (gateway `localhost`) | none |
| 7 | Europe | `auth.eu.wildstar-online.com` | `http://static.wildstar-online.com/banners/` |
| 9 | North America | `auth.na.wildstar-online.com` | `http://static.wildstar-online.com/banners/` |
| 12 | Public Test Realm | `auth.ptr.wildstar-online.com` | `http://static.wildstar-online.com/banners/` |
| 13 | PTR Mirror | `c1wsxdcd01.carbine.ncwest.ncsoft.corp` | `http://static.qa.wildstar-online.com/banners/` |
| 14 | Live Mirror | `c1wsmdcd01.carbine.ncwest.ncsoft.corp` | `http://static.qa.wildstar-online.com/banners/` |
| 15 | Bi-Weekly Mirror | `c1wsuall.carbine.ncwest.ncsoft.corp` | `http://static.qa.wildstar-online.com/banners/` |
| 24 | VM Development | `c1wsvs1m01.carbine.ncwest.ncsoft.corp` | `http://static.dev.wildstar-online.com/banners/` |

The gateway (`ncClientAuthServer`) is `cligate.ncsoft.com` for the live rows (7, 9, 12), `qa-cligate.ncsoft.com` for rows 3 and
13 to 15, `dev-cligate.ncsoft.com` for rows 1 and 24, and `localhost` for row 6. Every live row (7, 9, 12) uses the dead
`static.wildstar-online.com` banner host, so picking a different live row does not avoid the exit hang. Row 6 is the only row
without a banner host, and with it the client never makes the banner request. We have not tested whether the `static.dev.` and
`static.qa.` hosts resolve.

Source: `RealmDataCenter.csv`, the client's `DB\RealmDataCenter.tbl` converted to CSV (in the WildStar-UE5 `converted/tables/`
folder).

### 4.2 The executable

Two addresses are compiled into the executable as plain strings:

| Value | Where | Used for |
|---|---|---|
| `http://crash.na.wildstar-online.com/errors.php` | UTF-16 string at RVA `0xa42d20` | crash reports (section 6) |
| `wildstar.patcher.ncsoft.com` | ASCII string at RVA `0x9f57a8` | default for `/patcher` |

Also present in the executable but not observed to be used at runtime: legal links (rules of conduct and privacy policy for
`en`, `de`, `fr`), `www.wildstar-online.com` and a third-party `findmyorder.com`.

### 4.3 Text only (never contacted by the client)

`en-US.bin` messages mention `account.wildstar-online.com`, `support.wildstar-online.com` and
`login.wildstar-online.com/login`; one UI label names `devauth.carbine.ncwest.ncsoft.corp`. These are display text.

---

## 5. Store banners: `data.json` and `uploads/`

Used by the in-game store ("Storefront") and the welcome window: three banner positions with an image, a title and a body.

### 5.1 The request sequence (step 1 **verified** on the wire; the rest **inferred** from the code)

1. **`HEAD <base>data.json`**, where `<base>` is the row's `storeBannerDataUrlTemplate`. Seen on the wire:
   `HEAD /banners/data.json`, host `bezgelor.com`, port 80.
   The client reads two things from the response: the **status code**, and the **`Content-Length`** (it sizes the download
   from it). Status handling (RVA `0x1c42a0`, **verified** from the code):

   | Status | Result |
   |---|---|
   | below 300 (any 2xx, 1xx) | success |
   | 401, 403 | access denied |
   | 404 | file not found |
   | 408 | timeout |
   | any other 3xx, 4xx, 5xx | generic failure |

   Redirects are followed by WinHTTP before this check, so a `308` from `http` to `https` works (**verified** with a
   WinHTTP test program against your server for HEAD and GET).
2. **`GET <base>data.json`** with the header **`Range: bytes=<start>-<end>`** (the client downloads in ranges, function at RVA `0x1c3b70`).
   Every 2xx is accepted. The data is written into a buffer at the running offset, so the server should either honour
   the range (`206`) or send the whole file when the range covers all of it. For a small file one range from `0` to
   `Content-Length - 1` is what we expect.
3. The body is parsed as **UTF-8 JSON** (the parser at RVA `0x44e760` uses a hand-written tokenizer with whitespace
   ` \r\n\t` and structural characters `{ [ ] } , :`).
4. For each banner, the client fetches its image the same way (HEAD, then ranged GET) from
   **`<base>uploads/<path>`**, where `path` comes from the banner entry (the format string is `"%suploads/%s"`).
5. When every image is in, it raises the UI event `StoreBannersReady`.

Request details common to all of the client's web requests (**verified** from the code):

- `Accept: text/*, application/octet-stream` (images are not listed, so serve them regardless of `Accept`).
- **No agent string** (the WinHTTP session is opened without one, so expect an empty or missing `User-Agent`) and **no proxy**.
- Requests are made **without the HTTPS flag**, whatever the URL. So the configured base URL must be `http://`. If it were
  `https://` the client would speak plain HTTP to port 443. An `http://` URL that redirects to `https://` works.
- No authentication, cookies or custom headers.

If the first fetch fails, the client logs `failed to fetch store banner data` and shows no banners. It does not stop the game.

### 5.2 The JSON document

The root must be an **array**. If it is not, the parser logs `unknown store banner data` and gives up. An **empty array
`[]` is valid**: no banners, no errors. We recommend serving that first.

Each element is an object with these keys (names are exact and case sensitive):

| Key | Required | Meaning and format |
|---|---|---|
| `id` | yes | the banner's number. Read through a different accessor from the other keys, so we expect a **JSON number**. Used as `nStoreBannerId` for click tracking and for browser links. |
| `location` | yes | where it is shown, **as a string of a number**: `"0"` rotating banner (store front page and welcome window), `"1"` upper right, `"2"` lower right |
| `order` | no | sort position among banners of the same location, as a string of a number. Default `"0"` |
| `path` | yes | image file name, appended to `<base>uploads/`. The extension is taken from it, so use one the client can load: `.png`, `.jpg`, `.jpeg` or `.tga` |
| `type` | yes | what a click does, as a string of a number (table below) |
| `title` | no | an object of per-language text (below). If the key is missing the title is empty |
| `body` | no | same, for the longer text. If the key is missing the body is empty |
| `sup_id` or `filter_url` | by `type` | the target of the click (table below) |
| `ptr_sup_id` / `ptr_filter_url` | by `type` | the same, used instead when bit 0 of the realm row's flags (at `+0x4`) is set. We infer that bit means a PTR realm |

Everything except `id` is read through the client's **string** accessor and then converted, so **send numbers as strings**
(`"0"`, not `0`). We did not test what the client does with a bare number for those keys.

**`type` values** (the enum is registered in the client as `BannerPageType`; the numbers are **verified** from the enum
table and the parser's switch):

| `type` | Name | Click does | Extra key |
|---|---|---|---|
| `"0"` | Product | opens an offer group in the store | `sup_id` = offer group id |
| `"1"` | SearchTerm | searches the store | `filter_url` = the search text |
| `"2"` | Category | opens a store category | `sup_id` = category id |
| `"3"` | BrowserLink | opens a web page in the system browser | `filter_url` = the URL |
| `"4"` | OfferGroup | opens an offer group | `sup_id` = offer group id |
| `"6"` | Signature | opens the signature membership page | none |
| `"5"`, `7` and up | none | the banner is rejected (`unknown store banner data`) | |

**`title` and `body` are objects keyed by language**: `"en"`, `"de"`, `"fr"`, `"ch"`. The client picks the key that matches
`/lang`: `de`, `fr` and `ch` for German, French and Chinese, and `en` for everything else. **If the object exists but
lacks the active language's key, the banner is dropped** (`malformed store banner language data`). Always include `"en"`
and any language you serve.

### 5.3 A complete example

This is built from the parser, not captured from a real server, so treat it as our best reading:

```json
[
  {
    "id": 1,
    "location": "0",
    "order": "1",
    "path": "welcome.png",
    "type": "3",
    "filter_url": "https://bezgelor.com/",
    "title": { "en": "Welcome to Bezgelor", "de": "Willkommen bei Bezgelor", "fr": "Bienvenue sur Bezgelor", "ch": "Bezgelor" },
    "body":  { "en": "Read the news.",       "de": "Lies die News.",         "fr": "Lisez les nouvelles.",   "ch": "Bezgelor" }
  },
  {
    "id": 2,
    "location": "1",
    "path": "signature.png",
    "type": "6",
    "title": { "en": "Signature", "de": "Signature", "fr": "Signature", "ch": "Signature" },
    "body":  { "en": "", "de": "", "fr": "", "ch": "" }
  }
]
```

with the images at `http://bezgelor.com/banners/uploads/welcome.png` and `.../uploads/signature.png`.

### 5.4 Where the data goes in the game

(**Inferred** from the game's Lua.) `StorefrontLib.GetBanners()` returns each banner with `eLocation`, `nOrder`,
`strBannerAsset` (the cached image), `nStoreBannerId`, `eBannerProductType`, `nBannerProduct` and `strBannerProduct`. The
welcome window uses the location `0` banners; the store front page uses all three positions.

---

## 6. Crash reports: `errors.php`

When the game crashes, an error reporter (RVA `0x192440`) writes three files, then uploads them with one HTTP **POST**.

### 6.1 The request (from the code, **inferred**; no crash has been sent yet)

- **URL:** `http://crash.na.wildstar-online.com/errors.php`, taken from the executable at RVA `0xa42d20` (a variable at RVA `0xc886c0` could override it, but nothing sets it).
- **Plain HTTP**, no HTTPS flag (same as section 5), to the port in the URL.
- **`Content-Type: multipart/form-data; boundary="<boundary>"`** where the boundary has the form `%08x_MultipartBoundary_%08x`.
- **Parts**, in this order:

| # | Field name | Type | Content |
|---|---|---|---|
| 1 | `Id` | plain text | lines `Program=`, `Build=`, `Type=`, `Address=`, `Hash=`, `Machine=`, `Date=`, `Time=`, separated by CRLF. `Address` is a pointer; `Date` and `Time` are six digits each (`%02u%02u%02u`); `Type` is the error class (the code knows `Warning`, `Error`, `FatalError`, `Assert`) |
| 2 | `Info` | file, `application/octet-stream` | a text report: the exception, CPU and module information, and a call stack |
| 3 | `Dump` | file, `application/octet-stream` | a Windows minidump |
| 4 | `Log` | file, `application/octet-stream` | the game's log |

- The closing line is `\r\n--<boundary>--\r\n`. The upload is sized from the temporary file (`Content-Length`, not chunked).
- **The response is not read beyond the status code**, and nothing depends on it. Any answer, including `200` with an empty body, is fine.
- **Retry:** after a failed upload the client waits 30 seconds, doubling each time, before the next attempt.
- It sends only when all three files were written and a reporting flag is set.

We have not triggered a crash on purpose, so the field contents above are read from the code and not seen on the wire.
If you want to capture one, point the loader's rule at a logging endpoint (section 10).

### 6.2 A minimal endpoint

Accept the POST, read the multipart body, store the four parts under a report id, answer `200`. The `Hash` value in `Id`
is probably the crash signature to group reports by (**inferred**).

---

## 7. Shop and sign-in links

The four long URLs in the table (`+0x28`, `+0x30`, `+0x48`, `+0x50`) are templates the client **opens in the system
browser**. They have the placeholders `{AUTHNTOKEN}` and, for Steam, `{STEAMID}`. The client fills them in and runs the
result. **We have not seen any of them fire in our testing**, so the rest is **inferred** from the column names:

| Column | Probable use |
|---|---|
| `ncRedirectUrlTemplate` | single-sign-on hop to the ProtoBucks shop page |
| `ncRedirectUrlTemplateSignature` | the signature membership page |
| `steamSignatureUrlTemplate` | single-sign-on hop to the Steam subscription page |
| `steamNCoinUrlTemplate` | single-sign-on hop to the Steam ProtoBucks page |

The loader currently points all four at placeholder pages on `bezgelor.com` (section 8). Decide whether you want these
features, and what the pages are.

---

## 8. What the loader does to redirect all of this

WSMod is a `version.dll` that sits next to `WildStar64.exe`. It changes nothing on disk in the game folder other than
adding `version.dll` and a `wsmod\` settings folder.

Features involved, each a section in `wsmod\settings.ini`:

| Feature | Job |
|---|---|
| `args_fixer` | removes the program name from the front of the command line (section 3) |
| `custom_server` | supplies `/auth`, `/authNc`, `/lang`, `/patcher`, `/SettingsKey`, `/realmDataCenterId` when the game was started without them. One setting per argument, so the login, NCSoft login and patcher servers may differ. Defaults: all `bezgelor.com`, `en`, `WildStar`, `9` |
| `url_mapper` | overwrites addresses in memory, in the loaded table row and in the executable, using rules `old text -> new text`. The new text cannot be longer than the old one |
| `winhttp_timeout` | off by default. Gives every web request a time limit, so a dead host can never freeze the client |
| `stack_dump` | off by default. Diagnostic: logs every thread's call stack to a file |

The default `url_mapper` rules, which are in a new `settings.ini`:

| Rule | Old | New | Status |
|---|---|---|---|
| banner | `http://static.wildstar-online.com/banners/` | `http://bezgelor.com/banners/` | real: **please serve this** |
| crash | `http://crash.na.wildstar-online.com/errors.php` | `http://bezgelor.com/errors.php` | **placeholder** |
| auth | `auth.na.wildstar-online.com` | `bezgelor.com` | real |
| gateway | `cligate.ncsoft.com` | `bezgelor.com` | real |
| patcher | `wildstar.patcher.ncsoft.com` | `bezgelor.com` | real |
| shop (ProtoBucks) | the `login.wildstar-online.com/game/sso?...shop...protobucks` link | `https://bezgelor.com/shop/protobucks` | **placeholder** |
| shop (membership) | `https://shop.wildstar-online.com/product/signatureMembership` | `https://bezgelor.com/shop/membership` | **placeholder** |
| Steam subscription | the `login.wildstar-online.com/game/sso?...steam/subscription...` link | `https://bezgelor.com/shop/subscription` | **placeholder** |
| Steam ProtoBucks | the `login.wildstar-online.com/game/sso?...steam/protobucks...` link | `https://bezgelor.com/shop/protobucks` | **placeholder** |

All nine were applied in a real launch (**verified** from the loader's log): two in the executable, seven in the row. The
placeholder shop pages drop the `{AUTHNTOKEN}` and `{STEAMID}` parts of the originals; if you want those passed, the new text
has to fit within the old text's length, which is fine for any reasonable URL (the shortest of the four is 60 characters).

Because everything is a rule in a text file, **changing any of these needs no rebuild**.

---

## 9. Decisions we need from you

1. **Serve the store banners.** A `data.json` of `[]` at `http://bezgelor.com/banners/data.json` (with a correct
   `Content-Length` on `HEAD`) is the smallest thing that makes the login screen stop waiting on a dead host. Real banners
   follow the format in section 5.
   - Should it be under `/banners/`? That path is our choice. The rule is one line to change.
2. **The crash endpoint.** Tell us the URL. It must be `http://` (or redirect to `https://`). A `POST` that answers `200` is
   enough. Do you want to collect the reports? (Section 6.)
3. **The four shop and sign-in links** (section 7): which pages, if any, and whether the sign-in token should be passed on.
4. **`/realmDataCenterId`.** Is 9 the right row for you, or would you prefer a custom row? Rows are in the table in the game
   archive; the loader can only change the strings in an existing row, not add one.
5. **`/patcher`.** Does your server need the patcher host for anything? We found nothing in the client that contacts it.
6. **Port numbers.** We saw ports 6600 (STS) and 23115 (auth) open on `bezgelor.com`. The loader does not touch them.

---

## 10. Reproducing and testing

### 10.1 Without the loader: the hosts file

You can reproduce the fix with no mod at all: add a line to the machine's hosts file that points the dead name at a server
you control, for example `<your address> static.wildstar-online.com`, and serve `/banners/data.json` there. That uses
the original row-9 URL, so the command line from section 3 is all the client needs. The crash and shop links would still
go to their old names.

### 10.2 Checking the banner flow by hand

```
curl -I  http://bezgelor.com/banners/data.json              # must be 2xx with a Content-Length
curl -H 'Range: bytes=0-' http://bezgelor.com/banners/data.json
curl -I  http://bezgelor.com/banners/uploads/welcome.png    # every image in the JSON
```

A good `data.json` that parses but has a bad language key shows up in the client's own log as
`malformed store banner language data`.

### 10.3 Capturing a crash report

Run a local listener on any port and point the loader's crash rule at it (rule text must not be longer than the original
46-character URL, so use a short host), then force a crash. The POST arrives as described in section 6.

### 10.4 What the loader logs

`wsmod.log` in the game folder records every redirect it made, and with `winhttp_timeout` set to `log_requests = yes` every
connection and request: `connect bezgelor.com port 80`, `request HEAD /banners/data.json`. That is the quickest way to see
what the client asks your server for.

### 10.5 What we did not verify

- The shape of a real `data.json` from NCSoft. We never saw one; the schema comes from the parser.
- Whether `id` can be a string, and whether numbers are accepted for the other keys.
- The crash POST on the wire.
- That the shop and sign-in links ever fire, and what the client passes in `{AUTHNTOKEN}`.
- The `POST` redirect behaviour of WinHTTP (the HEAD and GET redirects were tested).
- What the patcher host is used for, if anything.
- Behaviour under Windows. All of our runs were under Wine (Bottles 67.11 with the `soda-11.0-10` runner).
