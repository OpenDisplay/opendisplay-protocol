# Claiming an OpenDisplay over BLE

Claiming installs a new SEC2 owner key on an unclaimed display. The user
selects the display, enters the six digits shown on its panel and clicks
**Claim**. The host saves the key and verifies it automatically. Existing
owners continue to use normal SEC2 authentication.

The [canonical definitions and test vectors in protocol PR #53](https://github.com/OpenDisplay/opendisplay-protocol/pull/53/files)
specify the wire format. See section 15 of `src/opendisplay_protocol.h` for
the message table, validation rules and exact cryptographic inputs. Protocol
3.0 withdraws legacy claiming. SEC2 remains version 2. BLE claim version 1
has one suite, numbered 1.

## Before selection

Configure the panel over BLE first unless it already has working settings.
Factory settings and custom mappings are both valid. Eligibility has no
boot-time limit. Claiming works offline without
pairing, a device gesture, a second confirmation or a reboot.

The host must have a direct local BLE adapter, a trusted input path and
durable storage restricted to the host account or browser profile. Reject
proxy and unknown routes before starting. Local plaintext keys are permitted.
Keep browser credentials isolated by origin. Home Assistant requires a local
authenticated session with validated TLS. Finish permissions and any store
unlock before the picker opens.

1. Read `SEC_STATUS` (`0x0054`) and send `Discover` on `BLE_CLAIM` (`0x0059`).
   Check SEC2 version 2, claim version 1, suite 1 and identical eight-byte
   UIDs. The `READ_IDENT` feature level `proto_minor` has a ceiling of 10
   independent of protocol 3.0. Use Discover to detect claim support.
2. Show eligibility. Only an explicit selection authorizes one Start.
   Discovery and status are advisory. The display checks again at Start,
   returning the first applicable refusal in this order. Locked takes
   priority over checking ownership, followed by already claimed, busy,
   missing configuration, unusable configuration and rate limited.
3. On refusal, end that selection and show the reason. While availability is
   visible, send Discover once per second if the display is busy or if a
   claimed display temporarily cannot authenticate. Refresh rate limits
   at countdown expiry. For reason 02 in Status or Refused, wait up to
   364 s from that reply for the correlated Recovery Update. Even an
   initial (02,04) requests a fresh check. A final (02,04) means recovery
   required. On timeout show status unknown and ignore late updates.
   Neither outcome permits automatic retries. Only an explicit new read
   requests another pass. Once eligible, offer in-app reselection without
   reopening the system chooser. Never start on a timer.

## One challenge, up to three submissions

On acceptance the display reserves the connection, configuration, panel and
workspace. It reports its maximum draw time, visibly clears the panel and
draws one fresh random code. The host opens the field only after Ready
confirms physical completion. Cancel if the panel did not refresh. The user
must be able to see the intended display privately. Anyone who sees the
digits can attempt a claim, and BLE relays can extend the connection's reach.

Accept six ASCII digits, including leading zeroes and an optional space
between triples. Require explicit submission. Invalid local input costs no
attempt. After either of the first two explicit mismatches, clear and refocus
the field and show the attempts left. Keep the connection, transaction,
code and pixels. Each correction uses fresh cryptographic material. The
third mismatch ends the challenge.

The display admits up to three Starts per rolling 600 seconds of continuous
uptime. Three failures whose Starts fall within that window add a 600-second
cooldown from the third failure. Show the longer applicable wait rounded up
to seconds. Disconnect and sleep preserve these limits. Restart clears them
and leaves durable ownership intact.

## Framing and proof

Before a session, both directions use plaintext ATT values of at most 20
bytes, even with a larger MTU. The ten-byte header carries `00 59`, kind,
fragment, a 32-bit serial T and a 16-bit submission ID S. T and S are
little-endian. Each fragment carries up to ten payload bytes. The largest
payload, the display's attempt number and 65-byte share, takes seven frames
and fits the 82-byte body budget. Claim and SEC2 can reuse one 82-byte
reassembly buffer. Give SEC2 exclusive ownership before reassembling the
reserved HELLO.

Discover and Start take fresh increasing serials per connection. Bind each
fragment to the connection instance, transaction, submission, kind and
offset. Process controls such as Cancel and Readiness before filtering old
submissions. Only the first correlated Share A fragment in the entry window
can open a submission. Debit it before parsing the share. The host increases
S without wrapping and checks the display's independent attempt count
(1 through 3). Ignore exact duplicates without restarting timers.

The host is A and the display is B in balanced
[SPAKE2](https://www.rfc-editor.org/rfc/rfc9382.html). Both validate
uncompressed P-256 shares and use fresh private scalars. The password
mapping uses [HKDF-SHA-256](https://www.rfc-editor.org/rfc/rfc5869.html)
with the six digits, a domain label, UID and display nonce. Its low memory
cost permits constrained displays but offers no memory-hard protection if a
verifier leaks. Keep digits and intermediate values out of logs and caches.

The host sends its full HMAC-SHA-256 confirmation first. The display checks
it before returning its own. Proofs bind the roles, versions, suite, UID,
both fresh contributions, transaction, timing fields, submission, attempt
and shares. Use the exact Ready lifetime sent on the wire. After mutual
confirmation derive separate keys for the 128-bit owner credential, Commit
and Receipt. The digits never travel over BLE.

## Timing

Use monotonic elapsed time including sleep. Proceed as soon as each step
is ready. The following limits include scheduling and delivery.

| Phase | Limit |
|---|---|
| Selection to Ready | Initially 65 s. Once Accepted arrives, use the declared draw maximum (up to 60 s) plus 5 s from the original selection. |
| Entry | Display grants 120 s from physical completion. Host expiry is first Ready fragment arrival plus reported lifetime minus 2 s once for delivery and submission transit. Both click and first fragment must precede their respective deadlines. |
| Retry | Send mismatch within 8 s of the first fragment and within 8 s of the click. Reopen within 250 ms of receipt and 1 s of transmission. Keep the later of each old expiry and its new deadline, 32 s from transmission on the display and 30 s from editable input on the host. |
| Exchange | Accept Commit before 15 s from the first submission fragment, even if entry has since expired. Reserve 1 s for Commit transit. Partial messages expire after 5 s without progress or at the phase deadline, whichever comes first. |
| Host wait | From the first possible Commit write, allow 5 s for storage and up to 5 s more for recovery. |
| Verification | On a healthy link with successful storage, verify within 30 s of the correct click. The reserved SEC2 handshake must finish within 8 s of authentication readiness. |

## Commit and recovery

After verifying the display proof, atomically stage the full UID, 28-byte
transaction identifier and owner key. Read them back durably before sending
Commit once. Keep unresolved transactions separate even for the same UID.
A name or BLE address cannot identify a credential.

**Before handoff**, abort on terminal errors and send Cancel once if still
connected. **Once Commit may have been sent**, never resend or cancel it.

### Host waiting and verification

Measure from the correct click on the host monotonic clock. Complete proof,
staging and readback by click+14 s and send Commit once by click+15 s.
Record **Tsend** just before the first possible Commit write, before awaiting
any fragment send. The display independently checks its strict acceptance
deadline. Neither acceptance time nor recovery start is signalled.

At Tsend+5 s change only the local wait to recovery. At Tsend+10 s without
evidence, end foreground waiting, show **Ownership unconfirmed** and keep the
pending key. Traffic never resets these waits. Neither boundary interrupts a
send or verification. Allow prompt exit. While active, continue reconciliation
in the background.

If Receipt is missing or invalid, query readiness on the original link and
T within 1 s of Tsend and every second thereafter. Never overlap a query
with Commit writes. Even the foreground wait can expire during a slow send.
If overdue, poll promptly after successful send completion while still
eligible and record the missed target for qualification. Stop on valid
Receipt, positive readiness, End, auth 04, send timeout, disconnect or
click+30 s. Ignore stale replies and retain unresolved credentials.

The first valid Receipt or positive readiness retires polling and partial
receipts and starts exactly one fresh `SEC_AUTH` (`0x0056`) HELLO with the
staged key and original UID. The original live link gets one reserved
handshake even with a full rate limit. From display readiness, including
delivery, allow 2 s for first HELLO arrival and 8 s for completion. The first
accepted fragment consumes the reservation. Poll expiry cannot truncate it.

Only mutual authentication for the original UID permits promotion. Require
durable UID and key readback before retiring the pending copy or reporting
success. Match callbacks by full UID and transaction across restarts.
If unconfirmed, keep each pending credential for ordinary verification
with fresh Status on reconnect or after transaction retirement on the same
link. Never transfer the reservation or automatically start another claim.
Allow explicit discard with warning or replacement after verification.

### Display ownership and cleanup

Finish accepted storage even after disconnect. Durable `OS2K` of the expected
generation commits ownership. Keep conflicting access blocked and readiness
pending while writing, draining or checking. On ambiguity reconcile without
waiting for a poll. Require positive evidence that no delayed write can land
before a fresh recovery pass. Apply the ownership table in Firmware_Unified's
`docs/SECURITY_V2.md` §10.1 in order, distinguishing I/O errors from missing
or invalid records. Never retry the write automatically.

On a live transaction, only confirmed absence of a durable new owner permits
End 08. Only a completed inconclusive pass after writer quiescence permits
End 09 or auth 04. Elapsed time decides neither. Keep unresolved access
blocked, retaining the expected generation and pending rate-limit outcome
through sleep. Resolve that outcome once on evidence. On restart establish
quiescence and evaluate records afresh without reconstructing the transaction.

Budget drain, redraw, retry, release and full reserved verification within
358 s from admission. Count only qualified overlap. Retire the pending live
interaction and unused reservation in time for cleanup when both windows
can no longer fit. Drop live output and reservation immediately on link loss.
Neither event creates an ownership result. Preserve isolated writer buffers
until safe release. Late evidence settles ownership without reviving output,
the reservation, panel work or the link pin.

Restore local content or a status page without exposing setup pixels to
readback. Cleanup failure cannot undo ownership. Keep the surviving link
through cleanup and reserved verification.
At final release rebase idle and absolute connection timers on the verified
link while preserving the session's authentication lifetime.

## Upgrading

| Host and firmware | Expected behavior for a new claim |
|---|---|
| Both support claim 1 | Use the three actions above. |
| Legacy host, updated firmware | The host may ask for a power cycle or report an unknown error. Update the host. Each legacy BLE `0x0055` fragment reaching claim dispatch, including Abort and Exit, gets `FF 55 sub 11` before drawing or spending a Start. Use `sub=00` if absent. |
| Updated host, legacy firmware | Report that compatible firmware is required before Start. Claiming is unavailable if the target has no compatible build. Never fall back to legacy proof. |
| Both legacy | Existing release behavior continues. |

Publish compatible builds and upgrade guidance together. Make the Python
library available before its Home Assistant consumer, and provide compatible
CLI and browser clients before releasing firmware. Check support for the
specific target and host combination. A version number alone cannot establish
compatibility. Preserve existing keys, rotation, authenticated release,
locked state and factory reset behavior throughout the upgrade.
