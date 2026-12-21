# Direct BLE claim and SEC_AUTH

Protocol 4.2, claim profile 02, suite 01. SEC2 stays at 02. Discovery is independent of READ_IDENT and mDNS 2.10, PIPE, and the specification version. Structures 2.21 and stored credentials are unchanged.

The `BleClaim` layouts in structures 2.21 and their generated mirrors
describe retired 0059 (`CMD_BLE_CLAIM`) only. Resolve every field annotation
against the [protocol 3.0 constants](https://github.com/OpenDisplay/opendisplay-protocol/blob/f3072d076f63447d19745107dc6a6cb4b9e912f9/src/opendisplay_protocol.h#L5014).
The 4.0 `OD_BLE_CLAIM_*` names apply only to the 005A profile
(`CMD_BLE_CLAIM_V2`), including its SEC_STATUS eligibility.

## Upgrade

Update both peers for new claims and storage recovery. Old and new claim paths never fall back or draw on an incompatible request. Existing owners keep their keys. Before upgrading firmware verify saved-owner access with a host that sends whole values. Legacy clients must send complete HELLO and FINISH values, declare a receive ceiling of 85–244 bytes and support effective write/notify/MTU of at least 86/85/89 with notifications enabled. Update incompatible clients or transports first. Do not reset or reclaim to upgrade. Claim may remain unavailable even where ordinary login works.

Old clients may label wait and eligibility as window and renders left, or interpret CHECKING_STORAGE as locked. Never infer the need for reset from these hints. Update presentation and recovery together.

## Allocation and framing

Wire constants below are hex, sizes, offsets and times decimal. Concatenate fields in order. Reserve 0059 permanently, keep 0055 disabled. Return FF 59 sub 11 on each dispatchable retired BLE value, like FF 55 sub 11, absent sub zero, no parsing or state creation. Wrong transport uses 0F. Never infer a claim from these errors. 005A is direct BLE only. Parse and answer it as plaintext even inside a SEC2 session. Never seal, decrypt or consume a session counter for it. Malformed sealed-looking plaintext gets ERROR 01. Dispatchable wrong-transport requests get ERROR 0F. A fresh SUBMIT without a challenge gets ERROR 02. Ignore stale callbacks and late input from retired interactions.

Whole mode uses one ATT Write Request and one notification per round with header 00 cmd sub 80. Require write/notify/MTU at least 101/97/104 for claim through installation and 86/85/89 for ordinary login and recovery. The display checks subscription, characteristic, stack and negotiated MTU on the live link.

For protocol 4.2 the host selects frag_max from the negotiated ATT MTU minus three, capped at 244 bytes. Use 20 when unknown. Enable notifications first. SEC_STATUS is unchanged. Below 101 append frag_max after H in START and keep that ceiling through installation. Otherwise retain the 12-byte START. HELLO carries frag_max at body offset 1, possibly in the second write. Whole HELLO still accepts legacy ceilings 85–244. The ceiling is excluded from cryptographic inputs. Never retry START on refusal.

Each acknowledged write or notification carries 00 cmd sub index|LAST chunk. Index starts at zero and increments by one per fragment. Set bit 80 hex only on the final fragment. A single fragment has marker 80. NACKs stay whole.

Host to device: START, SUBMIT, HELLO and FINISH may split at any byte even if they fit in one write. Each chunk carries at most frag_max minus four bytes. Non-final chunks must be nonempty. LAST must bring the total to the exact body length and may be empty. Silently discard partial input after more than five seconds between writes. Exclude loop stalls longer than two seconds from this gap. A busy display rejects ordinary login on the first HELLO fragment, subject to rate limiting. Send no reply for an accepted non-final write.

Device to host: fill each non-final chunk with exactly frag_max minus four bytes. The final chunk carries one to frag_max minus four bytes. Ignore notifications for unrelated commands. Allow five seconds per SEC_AUTH read and per subsequent claim fragment after the initial response. Keep the absolute claim deadline. Reject gaps, duplicates, interleaved messages of the same command and inconsistent lengths. Discard partial messages on error, disconnect or expiry. Only complete messages advance claim state or spend attempts. Freeze READY time at the first accepted fragment. No retransmission, long writes or deadline renewal.

Below the selected limits refuse START with REFUSED 09 and SEC_AUTH with error 11 or close if no reply fits. A refusal says nothing about the key. Keep saved credentials, do not advance to another and reconnect before trying again. Fragmentation does not apply to sealed records or other commands.

| 005A sub | Direction | Body at zero-based offsets | Bytes |
|---|---|---|---:|
| 10 START | host | 0 H[12] fresh random, first four bytes are not all zero, optional frag_max[1] | 12 or 13 |
| 90 READY | display | 0 UID[8], 8 fresh D[16], 24 R[4] LE ms, 28 B1[65] | 93 |
| 91 REFUSED | display | 0 reason, 1 wait[2] LE seconds | 3 |
| 11/12/13 SUBMIT | host | 0 Ai[65], 65 cAi[32] | 97 |
| A1/A2/A3 PROOF | display | 0 cBi[32] | 32 |
| B1/B2/B3 MISMATCH | display | 0 remaining = 3−i, 1 wait[2] LE seconds, 3 next B[65] only for i < 3 | 68/68/3 |
| 9F ERROR | display | 0 offending request sub (zero if absent), 1 terminal reason | 2 |

Slash groups encode i = 1,2,3 respectively. Values avoid v1 kinds 01–07 and 81–8C,8F. START selects the entire profile, H plus optional frag_max. No Discover, Accepted, separate IDs, polling, Commit, Receipt, cancel frame, reserved verification or asynchronous events. Reject unknown, inconsistent, misdirected or uncorrelated replies. Host cancellation closes the link.

Terminal reasons reuse SEC error meanings in a separate 005A scope. Use 01 for malformed constant, length, H or unknown sub, 02 for wrong phase or ordinal, 09 for invalid/equal point or identity after unmasking, 0A for RNG or arithmetic failure, 0F for wrong transport and 12 for draw failure. Reply only to a dispatchable request on a live connection, including before admission. No MISMATCH for these errors. End the affected challenge except for the accepted-writer rule below. Never emit an error on claim expiry.

## Status and admission

Request 00 54, reply exactly 19 bytes. Preserve FF 54 00 err. At offsets 0–2 send 00 54 02, 3 state (00 unclaimed, 02 claimed, 03 locked), 4 flags, 5–6 wait LE seconds, 7–14 serialized SEC2 UID, 15–16 session lifetime LE seconds, 17 dflags, 18 eligibility. Preserve SESSION_ACTIVE 02, RESET_PENDING 04, LEGACY_SECRETS 08, ROTATION_SUGGESTED 10 and CONFIG_LOCKED 40. Clear claim mode 01 and fresh 20, retired IDENT/MSD hints and dflags fresh 08. Never emit state 01. Preserve panel/reset/legacy dflags 01/02/04.

Preserve the existing eight SEC2 UID bytes without conversion across upgrades, status, READY, both proof exchanges and saved credentials (SECURITY_V3 §4.3). This includes the ESP32 zero prefix and BG22 big-endian encoding.

Set flags 80 for implemented R13 claim regardless of current eligibility or link capacity. Disabled builds clear it and zero offsets 5–6 and 18. When clear ignore these fields for R13, never infer eligibility or block ordinary owner login solely on missing capability. During uncertain storage such legacy status can expose only LOCKED. With 80 set, decode eligibility first. Status is advisory, never authorizes deletion, admission or proof.

On recognizable START check unsupported profile/build or inadequate link first. Send REFUSED 09 with zero wait if possible, otherwise close. Reject malformed supported START as ERROR. For supported valid START and capable status use first match below. REFUSED uses the eligibility number. Apply the same order inside a session. A supported valid START on a definitively claimed device gets REFUSED 03 with zero wait. No debit, reservation, drawing or session teardown on refusal.

| Value | Meaning |
|---|---|
| 01 | CHECKING_STORAGE, state 03 placeholder. Suspend login, claim and reset advice. Preserve credentials and cursor until later conclusive evaluation. |
| 02 | Definitive LOCKED, state 03 |
| 03 | CLAIMED, state 02 |
| 04 | GENERATION_EXHAUSTED, unclaimed G = 65535 |
| 05 | BUSY including incomplete exclusion, cleanup or already used connection |
| 06 | Missing configuration |
| 07 | Unusable panel |
| 08 | RATE_LIMITED |
| 00 | Eligible, status only |
| 09 | UNSUPPORTED, START refusal only |

04–08 and 00 require state 00. Only 08 carries positive wait in status/refusal. Compute ceil seconds to the later of rolling availability and fixed cooldown, zero if available. Count at most three admissions aged strictly under 600 s, retained through sleep and disconnect, cleared on cold restart. Settle once on durable ownership or definitive failure. Only if three admissions still in that history have all failed at settlement fix cooldown to settlement + 600 s. Never extend on reads. First two mismatches have zero wait. Third settles before encoding actual admission wait even during cleanup. No timed START.

## Exchange rules

Host starts one sleep-inclusive 180000 ms budget on selection before connection, firmware another on admission before drawing. Expiry wins at equality before progress and handoff. No renewal. Keep ordinary SEC2 waits and cap each installation wait and foreground cancellation by the remaining host budget. Fence callbacks on suspension if elapsed sleep is unknown. For known credentials use status first, then ordinary login for claimed or explicit selection for eligible unclaimed. For fresh selection send START directly once unless support already ruled out. Retry connection only before invocation. Correlated unsupported or unknown-command ends selection immediately. Silence consumes remaining time and proves nothing. Disconnect after invocation ends selection. Use a new link for a new selection.

Reserve all producers and pin link generation, configuration and G (greatest valid OS2K/OS2S generation including tombstones, default zero). Debit once. Draw a private uniform six-digit code, wait for physical completion and driver retirement, then prepare B1. Immediately before READY enqueue sample R = 180000 minus elapsed ms. Require 1–180000. Freeze accepted R bytes outside the reused buffer for all attempts. Rebuild only on definite rejection after borrow release, resampling R with unchanged B. Never hash a rejected sample. Validate matching profile, full UID against any prior identity, R and canonical B before input. Pin UID otherwise. Preserve any credentials first discovered at READY. Warn against stale glass. R never adjusts either clock.

Discard stale link/generation callbacks. Close silently on expiry. Close on interleaving before touching borrowed bytes, preserve accepted storage. Require one outstanding operation and transport release before dispatching immediate follow-up. Check phase, header and exact expected ordinal before copying into the single 128-byte body array. Only a valid SUBMIT envelope entering calculation spends an attempt. Only a wrong confirmation with valid point permits MISMATCH. Wipe failed arithmetic, retain digits/H/D/R for corrections, prepare one fresh B and advance once on accepted retry handoff. Validate remaining, wait, length, ordinal and replacement B before reopening input. No fourth B. Consume challenge before PROOF and retain only candidate and binding. Outside Entry a dispatchable stray SUBMIT returns 02 without debit. Serialize against FINISH acceptance. Before acceptance terminate provisional work and clean up once. After acceptance return only the error, preserving writer and private proof. No repeat write or early proof.

## Profile 02, suite 01

Profile and suite are implicit one-byte constants in the context only. ASCII strings have no terminator. || concatenates raw bytes. F concatenates each argument prefixed by its own unsigned 8-byte LE byte count. SHA is SHA-256, MAC is HMAC-SHA-256. HK(I,info,n) is HKDF-SHA-256 with IKM I, 32 zero salt bytes, raw info and n output bytes. Extract with MAC(salt,I), expand with MAC(PRK,previous || info || one-byte counter) starting empty at 01, concatenate and take first n bytes.

Use RFC 9382 §6 P-256 G, order q, distinct M and N as in tests/test_ble_claim_vectors.py. E(P) = 04 || BE32(x) || BE32(y), BE32 is exactly 32 big-endian bytes. Require finite on-curve canonical coordinates below p, reject infinity, equal A and B, identity unmasked or shared points and invalid scalars. Fresh independent uniform x,y in [1,q−1] per attempt by rejection sampling. Display samples uniformly by rejection from 000000 through 999999. Password is exactly six ASCII digits including leading zeroes, stripping only an optional middle space.

```
IA = "OD/claim/2/host"
IB = "OD/claim/2/display" || UID
wide = HK(password, "OD/claim/2/password" || UID || D, 40)
w = unsigned_big_endian(wide) mod q                (abort if zero)
B = E(yG + wN)                                    (sent first)
A = E(xG + wM)
K = x(decode(B) − wN) = y(decode(A) − wM)         (matching passwords)
TT = F(IA, IB, A, B, E(K), BE32(w))
Ke || Ka = SHA(TT)                                (16 + 16)
C = F("OD/claim/2/create-owner", IA, IB, 02, 02, 01, UID, H, D, R, i, A, B)
AAD = SHA(C)
KcA || KcB = HK(Ka, "OD/claim/2/ConfirmationKeys" || AAD, 32)
cA = MAC(KcA, TT)
cB = MAC(KcB, TT)
J = SHA(F(AAD, cA, cB))
K_dev = HK(Ke, "OD/claim/2/owner" || J, 16)
```

C constants in order are SEC2 version, profile, suite. i is a single byte 01–03. UID/H/D/R are exact 8/12/16/4 bytes. Split confirmation keys equally in order. Each peer uses its own password and K. Compare full 32-byte confirmations in constant time, host proves first. Display releases cB only after verifying cA. Host verifies cB before deriving and staging the candidate. No commit or receipt derivation. Keep secrets and challenge pixels out of logs, caches and persistent display content.

## SEC_AUTH and ownership

| 0056 sub | Request body | Response body | Bytes |
|---|---|---|---|
| 01 HELLO | 02, ceiling[1], Qc[64], Nc[16] | dflags[1], Qd[64], Nd[16] | 82/81 |
| 02 FINISH | tag_c[16] | tag_d[16], timeout[2] LE seconds | 16/18 |

Use the HELLO ceiling rules above. Fresh P-256 keys Q = BE32(x) || BE32(y) without 04, validated before ECDH, fresh random nonces. INSTALL = dflags 10 only on the provisional HELLO response, KEY_LEGACY clear there. Require INSTALL before sending installation FINISH and forbid it for ordinary login and recovery or status. Use pinned READY UID for installation and stored UID otherwise. Preserve SECURITY_V3 §§2,9 exactly for the cryptographic calculation.

```
Ta = "OD2/auth" || 02 || dflags || UID || Qc || Qd || Nc || Nd   (178 bytes)
Dk(k,label,t) = AES128-CMAC(k, 01 || label || 00 || t || 00 80)
K_ext = Dk(K_dev,"OD2/k-ext",UID)
PRK = AES128-CMAC(K_ext, BE32(ECDH shared x))
tag_c = Dk(PRK,"OD2/auth-c",Ta)
tag_d = Dk(PRK,"OD2/auth-d",Ta)
```

Bind exact received dflags in both proofs. Preserve OD2/h2d, OD2/d2h and OD2/sid via Dk(PRK,label,Ta), session lifetime, counters, replay and sealed transfers.

Keep FF 56 sub err (absent sub zero). Use 01 malformed including bad split, bad ceiling or version, 02 bad state, 03 rate limited, 06 unclaimed ordinary login, 07 wrong proof, 08 expired pending, 09 bad point, 0A crypto, 0B storage, 0C busy, 0E locked, 0F wrong transport. Use 11 unsupported link if reply possible, else close. Malformed current input retires affected pending state. No partial retention. Keep ordinary ten-event rolling 60 s limiter including well-formed HELLOs even when busy and failed proofs. Rate refusal precedes busy and does not count. Only the one owning-link provisional HELLO bypasses that admission and claim busy. Duplicate provisional HELLO after reply gets BUSY preserving pending transcript and expiry. FINISH without a pending HELLO gets BAD_STATE. While pending, FINISH more than 30 seconds after the HELLO reply gets EXPIRED. Before installation acceptance the earlier pending or claim expiry governs. Ordinary stall compensation cannot extend the claim. Claim expiry suppresses even errors.

Before HELLO durably stage and read back by UID and H || D (28 bytes). At serialized installation FINISH acceptance verify the client tag in constant time against the unexpired pending handshake and require elapsed time since admission below 180000 ms. Recheck the intact exclusive reservation, same live link and transaction generations, unchanged configuration revision, unclaimed state, unchanged G below 65535, no pending reset and no other writer. Never rerun START admission or charge another attempt. Consume authorization once, end pending expiry and revoke queued privileges. Write one atomic 28-byte claimed OS2K at G+1. Preserve writer through disconnect, reset and expiry. Follow Firmware_Unified docs/BLE_CLAIM_SEC2_SPEC.md R13, Recovery decision table, including rollback and migration. Require quiescence, independent durable CRC/origin/generation/key match and all required reads before activation and release of tag_d. A different durable owner remains authoritative and gets no installation reply. Inconclusive evidence blocks access and reset. If disconnect, reset or expiry wins before resolution, suppress the reply, abandon the provisional session, close the affected link and leave the writer and ownership decision to the existing evaluator. Late resolution cannot revive a reply. Never repeat the write.

On conclusive installation storage failure while the reply is still live, return SEC_AUTH FINISH STORAGE_ERROR (`FF 56 02 0B`) without a success proof or session. Inconclusive evidence stays with the existing evaluator. No plaintext installation error establishes whether a write landed. Exclude installation from the generic “previous state kept” comment on 0B.

Serialize final enqueue and retries against disconnect, reset and claim expiry. Retry only definite nonacceptance after release while live. On loss of authorization or indeterminate enqueue abandon unsent proof, invalidate session and close. Accepted enqueue is handoff even through later drain. Retire firmware deadline at handoff or abandonment, start cleanup once, preserve borrows and defer secondary repairs until then. Resolve ownership before queued reset, ahead of deferred repairs. Ordinary session clock runs from handoff of the success proof, conflicting commands get sealed BUSY during restoration.

Serialize cancellation with host FINISH invocation. From invocation assume possible delivery even on error. Never resend. Only timely complete verified reply and atomic durable promotion with readback permit success. Replace active credential, remove only matching pending and clear pass under UID lock with operation and revision checks. After possible delivery without verified promotion within the host deadline, close the link, report Ownership unconfirmed and retain the credential for ordinary recovery. On claimed reconnect resume frozen pass or try active then newest pending, persisting cursor. Only correlated ordinary FINISH AUTH_FAILED advances automatically. Pause on ambiguity, permit one explicit next if correlation unavailable. No eviction, polling or automatic fresh pass after exhaustion.
