/* ==========================================================================
 * opendisplay_protocol.h  --  OpenDisplay BLE wire-protocol contract
 * ==========================================================================
 *
 * PURPOSE
 *   Single source of truth for every value that travels on the OpenDisplay
 *   BLE wire: command opcodes, response/status bytes, auth states, error
 *   codes, and the sub-protocol constants for NFC and the sliding-window
 *   image PIPE. A new engineer or an AI agent should be able to implement a
 *   fully-correct client from THIS FILE ALONE, without reading firmware.
 *
 *   OD_PROTOCOL_VERSION 2.11  (MAJOR.MINOR; see VERSIONING POLICY below)
 *   LAST CHANGED        2026-12-12
 *
 *   SECTION 11 defines OPENDISPLAY, the standard: the smallest feature set
 *   every display and every client supports. Everything else is an extension.
 *
 * --------------------------------------------------------------------------
 * VERSIONING POLICY
 * --------------------------------------------------------------------------
 *   The version is MAJOR.MINOR and describes the SPEC in THIS file. It is a
 *   compatibility / documentation marker and is NOT transmitted on the wire.
 *   (The on-wire, negotiated PIPE_VERSION used by the 0x0080 sub-protocol is a
 *   separate field, versioned independently.)
 *
 *   Bump MAJOR (x.0) for a BREAKING wire change -- one that makes a peer built
 *   against the previous version misread bytes or lose interoperability:
 *     - changing the value or meaning of an existing opcode, response/status
 *       byte, auth state, or error code (e.g. the NFC 0x0082 -> 0x0083 move
 *       that defines 2.0);
 *     - changing an existing message's request/response layout, field size,
 *       endianness, or a framing rule (opcode width, envelope, auth gating);
 *     - removing or renumbering any existing command / response / error code.
 *   Reset MINOR to 0 on every MAJOR bump.
 *
 *   Bump MINOR (2.x) for a BACKWARD-COMPATIBLE addition -- old peers keep
 *   working unchanged, new peers gain capability:
 *     - adding a NEW command opcode, response/status byte, error code, NFC
 *       sub-command, or NFC record type that leaves existing ones untouched;
 *     - appending a NEW optional, length-discriminated field to an existing
 *       message that old parsers safely ignore;
 *     - widening a documented limit / range in a compatible direction.
 *
 *   NO bump for changes that do not alter wire behavior -- comment / spec
 *   clarifications, or adding an @targets entry when a firmware merely starts
 *   implementing an already-defined opcode. Record those in git history and
 *   reserve version bumps for real spec changes.
 *
 *   Rule of thumb -- "could a peer on the previous version misread the wire?"
 *     yes                         -> MAJOR
 *     no, but something new added -> MINOR
 *     neither                     -> no bump
 *
 * --------------------------------------------------------------------------
 * CHANGELOG  (newest first; entries accrue under "Unreleased" and roll into a
 *            new version heading on each bump -- see AGENT INSTRUCTIONS below)
 * --------------------------------------------------------------------------
 *   Unreleased (since 2.11)
 *     - Doc: 0x0047 slot_count. A firmware build may set a slot limit
 *       below OD_FLASH_SLOT_COUNT_MAX; a build that has one must cap
 *       slot_count at it. No wire change: hosts already take the slot
 *       range from slot_count.
 *     - Doc: unclaim keeps stored images. Only factory reset erases the
 *       raw-slot store or deletes the card's /OD files; 0x0057 UNCLAIM
 *       scrubs the secrets and the key and leaves the image store as it
 *       is. Corrects the 2.10 text, which named unclaim beside factory
 *       reset; no firmware erased images on unclaim. A raw-store factory
 *       reset erases every slot and may keep the superblock. No wire
 *       change.
 *     - BEHAVIOUR: select the lowest qualifying instance for SD and NOR.
 *       Conflicting ties disable SD storage or NOR deep power-down.
 *     - BEHAVIOUR: READ_IDENT byte 2 (proto_minor) now reports the
 *       implemented revision, superseding the 2.8 changelog's use of
 *       OD_PROTOCOL_VERSION_MINOR.
 *     - BEHAVIOUR: A raw store written by firmware before 2.10 is
 *       reformatted at its first mount; its slots are dropped. Every raw
 *       backend drops slots whose replay identity no longer matches.
 *     - BEHAVIOUR: config commits are refused with BUSY during transfers,
 *       store transactions, queued displays or refreshes. A commit
 *       invalidates pending PRELOAD arms, superseding 2.10's rule that
 *       config writes clear arms and abort stored uploads.
 *     - BEHAVIOUR: full-frame START classifies, takes the arm, replaces
 *       the transfer, then validates before acting on the arm. Error
 *       0x0A (OD_ERR_STORE_FAILED) also covers spending an invalidated arm.
 *     - BEHAVIOUR: the ERASE/DISPLAY two-byte application NACK is a
 *       recorded exception to the versioning policy's MAJOR rule. Devices
 *       send [0xFF][cmd_lo]. Hosts accept that and [0xFF][cmd_lo][index].
 *     - BEHAVIOUR: a stored upload disables automatic retries and
 *       fallbacks. A lost PRELOAD ACK requires confirmed disarm or legacy
 *       recovery before panel START, just like a confirmed arm.
 *     - BEHAVIOUR: PIPE END can refuse with 0xFF/0x82 after its ACK if
 *       completion fails to start. Direct and PIPE 0x73/0x74 report panel
 *       or store completion according to START.
 *     - BEHAVIOUR: 0x0085 checks a stale ETAG before a binding probe.
 *       Rectangle validation may follow binding. SEQ_UNSUPPORTED bars
 *       every step of the refused sequence; probe I/O may still occur.
 *     - BEHAVIOUR: action rule 2 skips bounded malformed entries. This
 *       changes ACTION_INFO rejected and which later entries can run.
 *     - Document the BLE LIST page budget and ACTION_INFO probe limits.
 *     - BEHAVIOUR: config BUSY includes [0xFF][0x45][0x01][0x00]. Back off
 *       on BUSY and retry from 0x0041 or resend 0x0045. A refused commit
 *       ends a chunked write. Host upload refresh or store work ends by
 *       its 0x73 / 0x74. A config commit remounts the raw store.
 *     - BEHAVIOUR: PIPE START origin refusals leave the transfer running.
 *       Other PIPE STARTs abort it after dispatcher and session gates,
 *       even with an unknown version or missing flags byte. A refused
 *       PRELOAD leaves the pending arm unchanged.
 *     - BEHAVIOUR: a config commit drops the volatile 0x0053 cycle.
 *     - Doc: SEC2 refuses a command that needs a session with the
 *       plaintext frame [0x00][cmd_echo][0xFE]; [0xFE][cmd_echo] is the
 *       legacy form. 0x0052, 0x0053 and the 0x0049 / 0x004D collision
 *       notes follow. No wire change.
 *     - Doc: 0x0085. Unified refuses PIPELINED, ignores the START refresh
 *       byte and takes one pass for a FAST sequence RECT. A refused START
 *       may leave an earlier transfer running. No wire change.
 *     - Doc: 0x0041, 0x0042 and 0x0052 replies are four bytes. The final
 *       0x0042 reply reports the commit. No wire change.
 *     - Doc: 0x004A. A missing completion notification leaves the outcome
 *       unknown; confirm with LIST. No wire change.
 *     - Doc: @targets of 0x0047-0x004D, 0x0084 and 0x0085 name the
 *       Unified targets. No wire change.
 *     - BEHAVIOUR: 0x0084 OPEN may send a panel binding probe on a build
 *       with panel candidates, even with flags bit 0 clear.
 *     - Doc: the 0x0084 OPEN flags byte is optional; absent = 0.
 *     - Add each further wire-spec change here as it lands. On the next version
 *       bump, move these under a new "MAJOR.MINOR (YYYY-MM-DD)" heading.
 *
 *   2.11 (2026-12-10)  -- action runner holds an event; slideshow
 *     - Behaviour revision: CMD_ACTION_FIRE (0x004D) holds an event during
 *       a sequence, a queued display or a refresh. A held FIRE survives
 *       disconnect. Request and reply layouts are unchanged.
 *     - Slideshow values are defined in opendisplay_structs.h 2.18.
 *       CMD_ACTION_INFO (0x004C) stays 10 bytes. Its active and inactive
 *       counts measure value support and wrap modulo 256. To probe one
 *       value, write the current config with only 0xB2 replaced by a table
 *       under 256 entries. Use known-supported values for everything else.
 *       Read 0x004C, then restore the original config.
 *     - Doc: 0x004C and 0x004D ACK on builds with the runner after
 *       admission. Builds without the runner return a two-byte NACK.
 *
 *   2.10 (2026-12-10)  -- image store on an SD card; LIST paging
 *     - ADDITIVE: the image-store commands 0x0047-0x004B may be backed by
 *       files on an SD card (FAT) instead of raw flash slots. No new opcode,
 *       status byte or slot state. CMD_FLASH_INFO from a card
 *       store appends [backend:1] = OD_FLASH_BACKEND_SD_CARD, read by length;
 *       absent = raw slots; unknown value = unknown store kind.
 *       Further bytes are ignored. The file format (/OD/NNN.ODF, 24-byte
 *       header + raw frame; OD_ODF_MAGIC, OD_ODF_HEADER_SIZE) is in the
 *       family banner.
 *     - ADDITIVE: every store has as many slots as fit, up to
 *       OD_FLASH_SLOT_COUNT_MAX (240), indices 0x00-0xEF; raw slots stopped
 *       at 32 before. 0xF0-0xFF are never slots, keeping slot ACKs clear
 *       of session statuses 0xFE and 0xFF. OD_FLASH_MAX_SLOTS
 *       (32) is now only the most records one CMD_FLASH_LIST reply carries.
 *       The LIST request takes an optional [start:1] (absent = 0) and the
 *       reply lists slots from there; firmware without it ignores the byte
 *       and lists from slot 0. A short page before the reported end is
 *       a read failure.
 *     - ADDITIVE: CMD_FLASH_PRELOAD with slot 0xFF disarms the requesting
 *       connection, including with no arm or no mounted store. Its ACK
 *       is [0x00][0x4A].
 *     - ADDITIVE: UPLOAD-START error OD_ERR_STORE_FAILED (0x0A, SECTION 4i)
 *       refuses a full-frame START (0x0070 or 0x0080) that took a PRELOAD
 *       arm when the slot cannot be opened. A host stops on any refusal
 *       or a lost or malformed reply and sends a new PRELOAD before retry.
 *       It disarms with PRELOAD 0xFF before returning to panel uploads.
 *     - Raw slots may live in a partition of the chip's own flash (esp32-idf)
 *       as well as in external SPI NOR; the wire bytes are the same.
 *     - BEHAVIOUR, one answer on every target where efr32bg22-slc and
 *       nordic-zephyr differed: CMD_FLASH_INFO with the store not mounted
 *       reports 0 for slot_count, slot_stride and capacity (nordic-zephyr
 *       sent its last probe values); CMD_FLASH_LIST while an upload is
 *       being stored is refused with [0xFF][0x48] (efr32bg22-slc listed).
 *     - BEHAVIOUR: CMD_FLASH_ERASE, CMD_FLASH_DISPLAY and CMD_FLASH_PRELOAD
 *       always refuse with [0xFF][cmd_lo] on every target. This includes
 *       CMD_FLASH_ERASE during a stored upload ([0xFF][0x49]). Slot ACKs
 *       echo the index.
 *     - BEHAVIOUR: a full-frame START takes its connection instance's arm
 *       before replacing any transfer or preparing the START. Dispatcher
 *       and session gate refusals and PIPE STARTs without flags or with
 *       an unknown version leave the arm pending, as do transfer aborts.
 *     - BEHAVIOUR: raw-slot FLASH_ERASE_ALL erases only slot headers.
 *       Unclaim and factory reset erase the full store. A config write
 *       aborts a stored upload, clears pending arms and
 *       remounts the raw-slot store, including on efr32bg22-slc.
 *     - Text brought in line with shipping firmware, 0x0047-0x004B: an
 *       unrouted opcode is NACKed (not silent) from 3.3.2; the status bytes
 *       are the standard 0x00 / 0xFF (the @conformance note is removed);
 *       nordic-zephyr implements the store too; a PRELOAD arm also diverts a
 *       PIPE full upload; the slot header is 32 or 256 bytes; a slot whose
 *       upload failed need not read WRITING; a failed card upload deletes
 *       its file. SECTION 4i gives the scope of the UPLOAD-START errors.
 *
 *   2.9  (2026-12-01)  -- the OpenDisplay standard; third-party firmware
 *     - NEW SECTION 11 -- OPENDISPLAY (THE STANDARD): the normative minimum for
 *       displays and clients (BLE + LAN, discovery, config read, mode-0 upload,
 *       frame layout, errors, security detection), the trust order for
 *       third-party firmware, and the extension table. A display that meets
 *       every display MUST there reports READ_IDENT proto_minor >= 9
 *       (OD_STANDARD_PROTO_MINOR). Firmware must not report 9 before it does.
 *     - MINOR: OD_ERR_CONFIG_READ_ONLY 0x02 (SECTION 4g): a display whose
 *       config cannot be written answers [0xFF][0x41|0x42][0x02][0x00].
 *     - MINOR: CMD_READ_IDENT fw_target 0x06 OD_IDENT_TARGET_TELINK (Telink
 *       TLSR825x, already sent by Firmware_Unified's telink-tlsr target) and
 *       0x80 OD_IDENT_TARGET_THIRD_PARTY (a display that implements the
 *       standard on firmware that is not OpenDisplay firmware).
 *     - Doc fix: CMD_CONFIG_READ with no stored config answers
 *       [0xFF][0x40][0x00][0x00]; the block said an empty config yields an ACK
 *       with total 0 (2.x firmware did that; readers accept both).
 *     - Doc fix: SECTION 9 rule 3: a second LAN client is REFUSED (its TCP
 *       connection is closed at once), not evicting the first; this is what
 *       firmware does.
 *     - Doc fix: CMD_DIRECT_WRITE_END's refresh byte is optional; a missing
 *       byte means 0 (FULL).
 *     - Doc: a display SHOULD answer an opcode it does not implement with
 *       [0xFF][cmd_lo] (UNIVERSAL FRAMING); clients time out either way.
 *
 *   2.8  (2026-12-01)  -- SEC2: claim, session and key opcodes
 *     - MINOR: the SEC2 security values firmware 3.x ships (Firmware_Unified
 *       docs/SECURITY_V2.md revision 2), adopted unchanged from its provisional
 *       od_sec2_wire.h: CMD_SEC_STATUS 0x0054, CMD_SEC_CLAIM 0x0055,
 *       CMD_SEC_AUTH 0x0056, CMD_SEC_KEY 0x0057 and their sub-opcodes
 *       (OD_SEC2_*); one error namespace OD_SEC_ERR_* (SECTION 4h); the sealed
 *       record (SECTION 10: status 0xE5, record NACKs 0xF1-0xF3, the claim-mode
 *       refusal [0xFF][cmd_lo][0xFD]); AUTH_STATUS_V2_REQUIRED 0x05;
 *       OD_ERR_CONFIG_SECRET_NEEDS_CLAIM / _KEY_MISMATCH (SECTION 4g);
 *       READ_IDENT tail flags bits 3-6 (OD_IDENT_FLAG_SEC_V2, _CLAIMED,
 *       _CLAIM_MODE, _LEGACY_SECRETS).
 *     - Kept MINOR on purpose: a 2.x peer reads every existing byte as before,
 *       and READ_IDENT reports OD_PROTOCOL_VERSION_MINOR as proto_minor, which
 *       hosts compare to detect features; a MAJOR bump would reset it to 0.
 *       What 3.x firmware no longer does (the v1 envelope of SECTION 8 and the
 *       0x0050 handshake) is a firmware-line change, described in SECTION 10.
 *     - Universal framing: the 3.x gate's auth-required frame is
 *       [0x00][cmd_lo][0xFE] (documented next to the 2.x shape).
 *
 *   2.7  (2026-11-29)  -- deep-sleep cycle
 *     - MINOR: CMD_DEEP_SLEEP (0x0053) extended form. After the existing
 *       [first:2 BE] the host may append [ver:1 = 0x01][flags:1][cycle:4 LE]
 *       [first32:4 LE]: sleep `first` now, then wake every `cycle` seconds.
 *       Flag bit0 PERSIST writes `cycle` into the stored
 *       PowerOption.deep_sleep_time_seconds when it differs; without it the
 *       cycle lives in RTC memory until a reset, a config write or the next
 *       extended 0x0053. Old firmware already ignores bytes past the first
 *       two, so it does the one-shot `first` and keeps its cycle. Unlike the
 *       short forms, the extended form is ACKed before the device sleeps:
 *       [0x00][0x53][status:1][cycle:4 LE] (OD_DEEP_SLEEP_CYCLE_*). A 2-byte
 *       ACK or silence means the target did not understand the tail.
 *       New NACK codes 0x03 BAD_ARGS and 0x04 PERSIST_FAILED; new constants
 *       OD_DEEP_SLEEP_EXT_VERSION, OD_DEEP_SLEEP_FLAG_*, OD_DEEP_SLEEP_MIN/
 *       MAX/PERSIST_MAX_SECONDS, OD_DEEP_SLEEP_EXT_LEN.
 *
 *   2.6  (2026-11-29)  -- drive-mode rectangles; the native-controller ask
 *     - MINOR: CMD_DRIVE_WRITE_START (0x0085) flag bit4 RECT with
 *       [x:2][y:2][w:2][h:2] LE after old_etag: the mode is drawn on that
 *       rectangle only. Whether a mode takes one, and how, is the config's to
 *       say: display_mode tail mode_flags AREA / FAST and rect_align
 *       (opendisplay_structs.h 2.9). RECT requires a non-zero, matching ETAG
 *       claim (BAD_ARGS without one) and is never substituted: temp_policy
 *       SUBSTITUTE refuses TEMP_RANGE instead. Firmware from 2.5 on refuses
 *       bit4 as reserved (BAD_ARGS), so a host can try it on any 2.5 device;
 *       DRIVE_WRITE_FLAG_RESERVED is now bits 5-7 (0xE0).
 *     - MINOR: OD_ERR_DRIVE_ETAG_MISMATCH on a MATCHING claim. A built-in
 *       controller (display_controller 0xB3) whose FAST mode needs its record
 *       of the glass, lost since (a power cut), refuses the write with 0x09 and
 *       KEEPS the displayed etag: the host sends the frame the glass shows in
 *       the mode whose lut_slot[0] is LOAD_STATE, claiming and re-naming the
 *       same etag, then retries. A mismatching claim still clears the etag.
 *     - ADDITIVE: CMD_READ_IDENT tail gains [board_len:1][board:board_len]
 *       after escapes: the release board this image was built for, ASCII, as
 *       in the release manifest's boards[].board (OD_IDENT_BOARD_MAX bytes at
 *       most; 0 = unknown). Lets a host pick the update image when several
 *       release boards share one chip. Read by length; no minor bump.
 *     - Doc: CMD_DIRECT_WRITE_END: an upload ACK and REFRESH_SUCCESS do not
 *       prove a panel is attached or that anything was drawn.
 *
 *   2.5  (2026-11-25)  -- drive-write etag (host-side priors)
 *     - MINOR: CMD_DRIVE_WRITE_START (0x0085) flag bit3 ETAG with a 4-byte
 *       old_etag (BE) after the header. A non-zero old_etag that is not the
 *       displayed etag is refused with OD_ERR_DRIVE_ETAG_MISMATCH 0x09 before
 *       any panel I/O (and the displayed etag is cleared). An accepted drive
 *       write clears the displayed etag; 0x0072 END's optional new_etag sets
 *       it once the refresh completes, as for 0x0070. Lets a host that sends
 *       only changed pixels (hold codes, opendisplay_structs.h 0xAE tail)
 *       prove the panel still shows its prior frame: a reboot, a boot or
 *       claim screen, an image-store draw or another host's write all leave
 *       etag 0. A host sends bit3 only to proto_minor >= 5 (CMD_READ_IDENT);
 *       older firmware does not check flags and would take the etag for data.
 *       Every target with OD_CAP_DRIVE_WRITE keeps a displayed etag now
 *       (OD_CAP_DISPLAYED_ETAG), not only those with OD_CAP_PARTIAL.
 *     - Doc: 0x0085 @flags names bit2 INLINE_LUT (rsv = inline table length).
 *     - (rolled in from "Unreleased (since 2.4)":)
 *     - Firmware 3.0 (Firmware_Unified, decided 2026-11-11): CMD_READ_IDENT tail (flags, limits, escapes)
 *       and one fw_target per MCU family (0x05 nRF52840); upload START NACK
 *       data bytes 0x08 NEEDS_MIGRATION and 0x09 PANEL_BUSY (section 4h);
 *       OD_ERR_DRIVE_PANEL_BUSY 0x08 (4e); CONFIG_WRITE NACK byte (4g);
 *       CMD_ACTION_INFO reply 10 bytes; CMD_POWER_OFF also cuts the MOSFET
 *       latch (no wire change).
 *
 *   2.4  (2026-11-06)  -- image store + action table (Firmware_Unified BG22)
 *     - MINOR: seven new opcodes in the free 0x0047..0x004F gap, landed from
 *       Firmware_Unified's efr32bg22-slc target where they shipped first as
 *       target-local experimental values (shared/core/od_dispatch_ops.h):
 *         0x0047 CMD_FLASH_INFO     store geometry (mounted/slots/stride/size)
 *         0x0048 CMD_FLASH_LIST     per-slot [index][state][crc32]
 *         0x0049 CMD_FLASH_ERASE    one slot, or all (FLASH_ERASE_ALL 0xFF)
 *         0x004A CMD_FLASH_PRELOAD  divert the NEXT 0x0070 upload into a slot
 *         0x004B CMD_FLASH_DISPLAY  queue a stored slot for display
 *         0x004C CMD_ACTION_INFO    0xB2 action-table load/fire statistics
 *         0x004D CMD_ACTION_FIRE    fire the HOST trigger
 *       plus RESP_ echoes 0x47..0x4D, FLASH_ERASE_ALL and OD_FLASH_MAX_SLOTS.
 *       Ordinary session-gated commands with bare NACKs (no error namespace).
 *       @collision notes on 0x0049 (ERASE_ALL ACK) and 0x004D (host_id
 *       0xFE/0xFF) vs the gate's 3-byte [00][cmd][FE|FF] frames.
 *       Payload layouts (FlashInfoResponse, FlashSlotRecord, ActionInfoResponse)
 *       and the 0xB2 action-table packet live in opendisplay_structs.h 2.3.
 *       Specified with the STANDARD status bytes (0x00 ACK / 0xFF NACK); the
 *       shipping BG22 handlers use 0x01/0x00 and are flagged @conformance in
 *       the family banner as a firmware defect.
 *     - Doc-only: FIRMWARE TARGET LEGEND gains "Unified" (Firmware_Unified).
 *
 *   2.3  (2026-11-03)  -- config-driven display driver (DRIVER_MIGRATION.md Rev 2)
 *     - CMD_DRIVE_WRITE_START (0x0085): full-frame write naming a config-declared
 *       drive mode at START; multi-pass is one transfer (one zlib stream across
 *       all frames). ACK is [mode][passes][temp_c] where `mode` is the mode
 *       ACTUALLY RUN (the device enforces the mode's temp_policy and may
 *       substitute) and temp_c is the device's best temperature estimate
 *       (int8, 0x7F = unknown). New opcode-scoped error namespace
 *       OD_ERR_DRIVE_* (SECTION 4e), including 0x06 TEMP_RANGE (policy=reject)
 *       and 0x07 SEQ_UNSUPPORTED (sequence contains an escape this target does
 *       not implement; refused before touching the panel). Silabs-first.
 *     - CMD_SPI_RAW (0x0084): debug/bring-up escape hatch driving the panel SPI
 *       bus directly (session-oriented OPEN/CMD/DATA/DATA_NOACK/BUSY/RESET/
 *       CLOSE sub-opcodes, OD_ERR_SPI_RAW_* namespace, SECTION 4f). Folded back
 *       from the Firmware_Silabs vendored copy where it shipped first -- parity
 *       restore, Silabs-only.
 *     - CMD_READ_IDENT (0x0046): plaintext device-identification read so a host
 *       can pick the right panel database entry for a device it has never seen
 *       (per-display panel_ic_type/geometry/color_scheme). Plaintext like 0x43/
 *       0x44: identity is needed before a host can know WHAT it is pairing
 *       with, and it carries no secrets. (The driver-migration review proposed
 *       "0x0043"; that opcode is CMD_FIRMWARE_VERSION, so 0x0046 -- the next
 *       free slot in the plaintext info family -- is assigned instead.)
 *     - RESP_ echo bytes for the three opcodes (0x46/0x84/0x85).
 *     - Companion payload layouts (drive-mode/lut/calibration/panel config
 *       packets 0xAE-0xB1, the 0x80+ length-prefixed packet format, drive
 *       sequence escapes) live in opendisplay_structs.h 2.2.
 *     (entries below accrued under "Unreleased (since 2.2)" and roll into 2.3:)
 *     - LAN framing: cap the WIRE frame ([len:2 LE] prefix + payload) at a new
 *       constant OD_LAN_MAX_FRAME (4096); OD_LAN_MAX_PAYLOAD is now DERIVED as
 *       OD_LAN_MAX_FRAME - 2 = 4094 (was a standalone 4096, which made the max
 *       wire frame an awkward 4098). Senders MUST keep payloads <= 4094 and
 *       receivers MUST reject len > 4094. Breaking only for senders that framed
 *       4095/4096-byte payloads (none deployed); max DIRECT_WRITE chunk data on
 *       LAN is now OD_LAN_MAX_PAYLOAD - 2 = 4092.
 *     - BLE framing: add OD_BLE_MAX_FRAME (256) as the named BLE transport
 *       ceiling -- the ATT MTU, counting opcode(1) + handle(2) + value, so the
 *       usable single-write value is 253. This is the BLE peer of
 *       OD_LAN_MAX_FRAME and codifies a limit the wire already had: PIPE_MAX_FRAME
 *       (244) is the frame ceiling, and nRF peripherals are hard-capped at ATT MTU
 *       247 (payload 244) by the SoftDevice. Peers SHOULD declare their GATT value
 *       length and preferred MTU at OD_BLE_MAX_FRAME rather than the 512 ATT
 *       maximum, so an oversize write draws ATT error 0x0D instead of being
 *       silently dropped. Breaking only for peers that wrote >253 bytes in a
 *       single GATT write (none deployed -- HA's GATT client caps at 244 and
 *       rejects larger writes outright).
 *     - DOC-ONLY: expand the CMD_FIRMWARE_VERSION (0x0043) @response layout to
 *       spell out the [shaLen:1][sha:shaLen] and optional trailing [patch:1]
 *       bytes (shaLen = ASCII SHA byte count 0..40; missing patch => 0), matching
 *       what shipped firmware already emits. Backported from Firmware's vendored
 *       copy. No wire change, no version bump.
 *
 *   2.2  (2026-07-22)
 *     - MINOR: new SECTION 9 -- NETWORK TRANSPORT (LAN). Documents the WiFi/LAN
 *       transport as a first-class, implement-from-this-file-alone contract:
 *       framed TCP ([len:2 LE][payload], payload 1..OD_LAN_MAX_PAYLOAD) over a
 *       plaintext OR TLS-PSK channel selected by isEncryptionEnabled(). Adds the
 *       OD_LAN_* constants (OD_LAN_TCP_PORT 2446u, OD_LAN_TLS_PORT 2447u,
 *       OD_LAN_MAX_PAYLOAD 4096u, OD_LAN_MDNS_SERVICE "_opendisplay._tcp",
 *       OD_LAN_READ_TIMEOUT_S 30u). No new opcodes, no struct change: the
 *       plaintext port comes from WifiConfig.server_port (default OD_LAN_TCP_PORT)
 *       and the TLS port is DERIVED as server_port + 1. Additive -- BLE peers on
 *       2.1 are unaffected (no wire bytes on the existing BLE path change).
 *
 *   2.1  (2026-07-18)
 *     - MINOR: new CMD_POWER_OFF (0x0052) -- explicit hard rail-cut via the
 *       D-FF power latch; wakes ONLY on a physical button. Fire-and-forget
 *       (ACK queued best-effort, usually dies before the rail is cut). Adds
 *       RESP_POWER_OFF (0x52) and the scoped OD_ERR_POWER_OFF_* namespace
 *       (SECTION 4d).
 *     - CMD_DEEP_SLEEP is opcode 0x0053. It documents its optional one-shot
 *       [seconds:2 BE] wake-timer payload (originally shipped on 0x0052,
 *       Firmware PR #97) and gains the scoped OD_ERR_DEEP_SLEEP_* NACK
 *       namespace (SECTION 4c: 0x00 unsupported, 0x01 disabled, 0x02
 *       not-battery). Client rule: 0x01/0x02 mean "rejected, still awake".
 *     - BREAKING vs shipped firmware: CMD_DEEP_SLEEP moved 0x0052 -> 0x0053,
 *       swapped with CMD_POWER_OFF so power-off takes the lower number. Since
 *       0x0052 = deep-sleep shipped in Firmware PR #97, a peer on the old
 *       mapping now hits the wrong command. Corrected in place within the
 *       (unreleased) 2.1 line rather than a MAJOR bump (amended 2026-07-19).
 *     - BEHAVIORAL: target design for CMD_DEEP_SLEEP (0x0053) on D-FF-latch
 *       ESP32 changes from power-off to timer-wake deep sleep (latch held, like
 *       non-latch boards); the hard rail-cut is CMD_POWER_OFF (0x0052).
 *     - Doc-only: LANGUAGE / LINKAGE RULE now requires macro VALUES to stay
 *       simple (literal or reference to a prior macro) so the header stays
 *       parseable by tools/gen_python_protocol.py. No wire bytes change.
 *
 *   2.0  (2026-07-15)
 *     - Initial shared protocol contract: one self-documenting header vendored
 *       into all firmware repos (Firmware, NRF54, Silabs, NRF52811).
 *     - BREAKING: NFC endpoint moved 0x0082 -> 0x0083 to resolve the collision
 *       with CMD_PIPE_WRITE_END; clean cutover, no legacy alias. This move
 *       defines the 2.x line.
 *     - Union superset of every repo's commands / responses / auth states /
 *       error codes, with per-opcode tagged spec blocks.
 *     - Established MAJOR.MINOR versioning policy, this changelog, and the
 *       LAST CHANGED field.
 *     - Opcode-scoped, prefixed NACK error namespaces (OD_ERR_PARTIAL_* for
 *       0x76, OD_ERR_PIPE_START_* for the 0x80 START, NFC_ERR_* for 0x83) and
 *       the scoping rule that data[0] is always decoded in the scope of the
 *       echoed opcode -- there is no global error enum, and byte values are
 *       reused across namespaces with different meanings. Names/comments only;
 *       no wire bytes change (these constants are new in 2.0, unconsumed).
 *
 * --------------------------------------------------------------------------
 * AGENT INSTRUCTIONS -- changelog upkeep (perform on EVERY edit to this file)
 * --------------------------------------------------------------------------
 *   1. Set LAST CHANGED (top) to the date of your edit.
 *   2. Add a bullet describing the change under "Unreleased (since x.y)".
 *   3. Classify the change via the VERSIONING POLICY above: breaking => MAJOR,
 *      backward-compatible addition => MINOR, doc-only => no bump.
 *   4. VALIDATE before finishing: confirm the accumulated "Unreleased" entries
 *      are consistent with OD_PROTOCOL_VERSION. If ANY entry is breaking, MAJOR
 *      must be bumped; if any adds wire capability, at least MINOR must be
 *      bumped. When a bump is warranted: update OD_PROTOCOL_VERSION_MAJOR /
 *      _MINOR / _STR, add a new "MAJOR.MINOR (YYYY-MM-DD)" heading, move the
 *      Unreleased entries beneath it (reset MINOR to 0 on a MAJOR bump), and
 *      leave "Unreleased (since x.y)" empty.
 *   5. Never delete or rewrite historical entries -- the changelog is append-only.
 *
 * CANONICAL LOCATION
 *   opendisplay-protocol/src/opendisplay_protocol.h
 *
 *   VENDORED COPY IN FIRMWARE REPOS -- DO NOT EDIT THERE.
 *   Sync every copy byte-for-byte via tools/sync_protocol_header.py:
 *       Firmware/include/opendisplay_protocol.h
 *       Firmware_NRF54/src/opendisplay_protocol.h
 *       Firmware_Silabs/opendisplay_protocol.h
 *       Firmware_NRF/opendisplay_protocol.h
 *   CI runs `sync_protocol_header.py --check` (a hash compare) in each repo.
 *
 * LANGUAGE / LINKAGE RULE
 *   MACRO-ONLY. Every constant is a `#define`, `u`-suffixed. Macros have no
 *   linkage, so this header is safe to `#include` from C and C++ translation
 *   units with NO `extern "C"` block. Do not add typedefs, enums, structs, or
 *   functions here -- those are per-repo and belong in opendisplay_structs.h /
 *   opendisplay_constants.h. Keep the include guard OPENDISPLAY_PROTOCOL_H so
 *   the vendored copies are drop-in replacements.
 *   KEEP MACRO VALUES SIMPLE: an integer literal (0x...u / ...u), a string
 *   literal, or a reference to a macro already defined above. No expressions
 *   (e.g. `(1u << 3)`), casts, or multi-token values. This keeps the header
 *   parseable by tools/gen_python_protocol.py, which mirrors these constants
 *   into src/opendisplay_protocol.py (the Python single-source equivalent of
 *   the byte-for-byte firmware vendoring) and hard-errors on any other shape.
 *
 * --------------------------------------------------------------------------
 * UNIVERSAL FRAMING
 * --------------------------------------------------------------------------
 *   REQUEST (host -> device):
 *       [cmd_hi][cmd_lo][payload...]
 *     - Opcode is 2 bytes, BIG-ENDIAN (e.g. 0x0041 -> bytes 0x00 0x41).
 *     - Payload layout is per-command (see each @request below). Multi-byte
 *       payload fields are LITTLE-ENDIAN unless a block says "BE".
 *
 *   RESPONSE / NOTIFICATION (device -> host):
 *       [status][cmd_echo][data...]
 *     - status   : 0x00 = ACK (RESP_ACK)
 *                  0xFF = NACK (RESP_NACK); a NACK's data[0] is often an
 *                         error code (OD_ERR_PARTIAL_* / OD_ERR_PIPE_START_* /
 *                         NFC_ERR_* / handler-local).
 *                  0xFE = legacy auth required (RESP_AUTH_REQUIRED).
 *                         SEC2 carries this value in data[0]; see AUTH GATING.
 *     - cmd_echo : the LOW byte of the command (RESP_* mirror the low byte of
 *                  the matching CMD_*; e.g. CMD_CONFIG_WRITE 0x0041 echoes
 *                  RESP_CONFIG_WRITE 0x41).
 *
 *   NACK ERROR-CODE SCOPING RULE (READ THIS)
 *     - The NACK error code in data[0] is ALWAYS interpreted in the SCOPE of the
 *       echoed opcode (byte 1). There is deliberately NO single global error
 *       enum: each opcode's handler owns its own prefixed namespace, so the same
 *       byte value carries DIFFERENT meanings under different opcodes.
 *     - Concrete overlap: a NACK byte 0x03 means OD_ERR_PARTIAL_RECT_OOB under a
 *       0x76 NACK ([0xFF][0x76][0x03][0x00]) but OD_ERR_PIPE_START_SIZE_MISMATCH
 *       under a 0x80 NACK ([0xFF][0x80][0x03][0x00]). Decode data[0] only after
 *       you know byte 1. See SECTION 4 for the full per-opcode error namespaces.
 *     - Some frames are unsolicited device->host notifications (refresh
 *       success/timeout); they use the same [status][echo] shape.
 *
 *   UNKNOWN OPCODES (2.9)
 *     - A display SHOULD answer an opcode it does not implement with the
 *       2-byte NACK [0xFF][cmd_lo] rather than staying silent. Older firmware
 *       stays silent, so a client MUST time out on every wait and treat
 *       silence on an optional opcode like [0xFF][cmd_lo].
 *
 *   ENCRYPTED ENVELOPE (when a security session is active):
 *       [cmd:2 BE][nonce:16][ciphertext][tag:12]
 *     - Inner plaintext (what the ciphertext protects): [len:1][payload]
 *       where len is the payload byte count.
 *     - AAD (additional authenticated data) = the 2 plaintext opcode bytes.
 *     - AEAD = AES-128-CCM, 12-byte tag (ENCRYPTION_TAG_SIZE), 16-byte nonce
 *       (ENCRYPTION_NONCE_SIZE); the CCM 13-byte nonce is nonce[3..15].
 *     - ALWAYS-PLAINTEXT commands/responses (never encrypted, so a client can
 *       bootstrap a session): AUTHENTICATE (0x50) and FIRMWARE_VERSION (0x43);
 *       on Firmware_Silabs, READ_MSD (0x44) is also plaintext.
 *
 *   AUTH GATING
 *     - Firmware 3.x (SEC2, SECTION 10) drops a gated request that requires
 *       a session and replies in plaintext [0x00][cmd_echo][0xFE]
 *       (RESP_AUTH_REQUIRED). The plaintext set is AUTHENTICATE (0x0050,
 *       refused), FIRMWARE_VERSION, READ_MSD, READ_IDENT and the SEC_*
 *       handshake opcodes (0x0054-0x0056).
 *     - The legacy two-byte auth refusal is [0xFE][cmd_echo].
 *
 *   CHUNK BUDGETS (max DATA bytes per frame, image/direct-write path)
 *     - Unencrypted : 230 bytes.
 *     - Encrypted   : 154 bytes  (packet = cmd2 + nonce16 + len1 + 154 + tag12
 *                     = 185 <= MTU-derived ceiling). Config chunks are capped
 *                     separately at CONFIG_CHUNK_SIZE (200).
 *
 * --------------------------------------------------------------------------
 * FIRMWARE TARGET LEGEND (used by @targets below)
 * --------------------------------------------------------------------------
 *   Firmware   : combined nRF52840 + ESP32 (PlatformIO). Implements PIPE
 *                (0x0080/0x0081/0x0082) and 0x0045/0x0075/0x0076/0x0077.
 *                NO NFC. Here 0x0082 == PIPE_WRITE_END.
 *   NRF54      : Firmware_NRF54 (nRF54, Zephyr). Implements NFC (0x0083) and
 *                0x0045/0x0075/0x0076/0x0077. NO PIPE 0x0080/0x0081.
 *   Silabs     : Firmware_Silabs (EFR32 Flex). Config r/w/chunk, fw-ver, MSD,
 *                auth, reboot, DFU, deep-sleep, direct-write, LED activate/stop,
 *                NFC (0x0083). NO 0x0045 / 0x0076 / 0x0077 / PIPE.
 *   NRF52811   : Firmware_NRF (nRF52811, minimal). Config r/w/chunk (NO 0x0045),
 *                direct-write, LED_ACTIVATE (NO LED_STOP), reboot, fw-ver, MSD,
 *                auth, DFU, deep-sleep. NO NFC / PIPE / partial / buzzer.
 *   Unified    : Firmware_Unified, the one-repo replacement for the four
 *                above (targets esp32-idf / nordic-zephyr / efr32bg22-slc).
 *                Listed only where it implements something the four do not;
 *                the per-target build capability is named on the @targets
 *                line (e.g. "Unified (efr32bg22-slc, OD_CAP_IMGSTORE)").
 *
 * --------------------------------------------------------------------------
 * TAG CONVENTION (every opcode block below is uniform + line-anchored so that
 * `grep '@opcode'`-style tooling and agents can parse it)
 *   @opcode  @name  @dir       identity + direction
 *   @request                   byte-by-byte layout (offsets, sizes, endianness)
 *   @response                  each distinct status/echo/data frame
 *   @errors                    NACK / error codes this opcode can return
 *   @state                     sequencing, preconditions, timeouts
 *   @limits                    payload / chunk budgets
 *   @targets                   which firmwares implement it
 *   @changed / @since          history (wire-visible changes)
 *   @collision                 only where a byte value is reused
 * ========================================================================== */

#ifndef OPENDISPLAY_PROTOCOL_H
#define OPENDISPLAY_PROTOCOL_H

/* Wire-protocol revision, MAJOR.MINOR. See VERSIONING POLICY in the banner for
 * when to bump which number. This marker describes the spec and is NOT sent on
 * the wire (the negotiated 0x0080 PIPE_VERSION is a separate field). */
#define OD_PROTOCOL_VERSION_MAJOR      2u
#define OD_PROTOCOL_VERSION_MINOR      11u
#define OD_PROTOCOL_VERSION_STR        "2.11"

/* ==========================================================================
 * SECTION 1 -- COMMAND OPCODES (16-bit, big-endian on the wire)
 * ==========================================================================
 * Config-packet-type bytes (the payload's first byte for CONFIG_WRITE TLVs)
 * are NOT defined here -- they live in each repo's opendisplay_structs.h /
 * opendisplay_constants.h and diverge per target. Comment-only reference:
 *     0x01 system        0x02 manufacturer   0x04 power
 *     0x20 display       0x21 led            0x23 sensor
 *     0x24 data_bus      0x25 binary_inputs  0x26 wifi
 *     0x27 security      0x28 touch          0x29 passive_buzzer
 *     0x2A nfc           0x2B flash          0x2C data_extended
 * ========================================================================== */

/* --------------------------------------------------------------------------
 * @opcode: 0x000F   @name: CMD_REBOOT   @dir: host->device
 * @request:  [0x00][0x0F]  (no payload)
 * @response: none on most targets (immediate reset, BLE link drops). Silabs
 *            may ACK before resetting; treat a dropped connection as success.
 * @errors:   none
 * @state:    if security enabled, session required (except on the no-ACK path).
 * @limits:   -
 * @targets:  Firmware | NRF54 | Silabs | NRF52811
 * -------------------------------------------------------------------------- */
#define CMD_REBOOT                     0x000Fu

/* --------------------------------------------------------------------------
 * @opcode: 0x0040   @name: CMD_CONFIG_READ   @dir: host->device
 * @request:  [0x00][0x40]  (no payload)
 * @response: one OR MORE notifications (chunked), each:
 *              [0x00][0x40][chunk_number:2 LE][total_len:2 LE on chunk 0 only][data...]
 *            chunk_number counts from 0; total_len (uint16 LE) is present ONLY
 *            on chunk 0 and gives the full config byte length. A reader
 *            reassembles by chunk_number up to total_len and drops exact
 *            repeats.
 *            NO STORED CONFIG: [0xFF][0x40][0x00][0x00] (corrected in 2.9:
 *            this block used to give an ACK with total_len 0 instead).
 *            2.x firmware answered an empty config with
 *            [0x00][0x40][0x00 0x00][0x00 0x00]; readers treat that, and any
 *            total_len 0, as "no config" too.
 * @errors:   [0xFF][0x40][0x00][0x00]: no stored config, or storage-init
 *            failure. Either way the host cannot upload.
 * @state:    session required when security enabled.
 * @limits:   each frame's data <= MAX_RESPONSE_DATA_SIZE (100) minus its header.
 * @targets:  Firmware | NRF54 | Silabs | NRF52811
 * -------------------------------------------------------------------------- */
#define CMD_CONFIG_READ                0x0040u

/* --------------------------------------------------------------------------
 * @opcode: 0x0041   @name: CMD_CONFIG_WRITE   @dir: host->device
 * @request:  single-frame (total <= 200): [0x00][0x41][config_data...]
 *            chunked (total > 200): [0x00][0x41][total:2 LE][data:200]
 *              -> the first frame MUST carry a FULL 200 data bytes (payload =
 *                 2 + 200 = 202); a short first chunk makes firmware take the
 *                 single-frame path and NACK the following 0x42 chunks.
 *              -> remaining bytes follow as CMD_CONFIG_CHUNK (0x0042) frames.
 * @response: [0x00][0x41][0x00][0x00] on accept of the write or first chunk.
 *            A chunked write commits on the final 0x0042; see its response.
 *            [0xFF][0x41] on error, with the suffix below where applicable.
 * @errors:   NACK on malformed TLV, size overflow or bad chunk sequencing.
 *            Typed NACK: [0xFF][0x41][err][0x00] (SECTION 4g).
 *            At commit, 0x01 OD_ERR_CONFIG_WRITE_BUSY during any transfer,
 *            store transaction, queued display or refresh (SECTION 4g).
 *            0x02 OD_ERR_CONFIG_READ_ONLY when the config cannot be written
 *            (ManufacturerData.firmware_flags CONFIG_READ_ONLY, SECTION 11.7).
 *            OpenDisplay firmware from 2.9 also refuses (err 0x00) a config
 *            whose 0x02 packet has firmware_flags THIRD_PARTY set.
 * @state:    session required when security enabled. Device computes
 *            expectedChunks = ceil(total / 200).
 *            See SECTION 4g for commit and PRELOAD arm rules.
 * @limits:   CONFIG_CHUNK_SIZE 200; first chunk payload 202
 *            (CONFIG_CHUNK_SIZE_WITH_PREFIX).
 * @targets:  Firmware | NRF54 | Silabs | NRF52811
 * -------------------------------------------------------------------------- */
#define CMD_CONFIG_WRITE               0x0041u

/* --------------------------------------------------------------------------
 * @opcode: 0x0042   @name: CMD_CONFIG_CHUNK   @dir: host->device
 * @request:  [0x00][0x42][chunk_data...]  (up to 200 bytes; continuation of a
 *            chunked CONFIG_WRITE started at 0x0041).
 * @response: [0x00][0x42][0x00][0x00] per accepted chunk; final chunk
 *            commits + reloads config.
 *            [0xFF][0x42] on overflow / no active write / bad total.
 * @errors:   NACK if no active chunked write, or received > declared total;
 *            [0xFF][0x42][0x01][0x00] OD_ERR_CONFIG_WRITE_BUSY at commit
 *            during any transfer, store transaction, queued display or
 *            refresh (SECTION 4g).
 *            [0xFF][0x42][0x02][0x00] OD_ERR_CONFIG_READ_ONLY (SECTION 4g).
 * @state:    follows a chunked 0x0041 START; count <= MAX_CONFIG_CHUNKS.
 *            See SECTION 4g for commit and PRELOAD arm rules.
 * @limits:   <= CONFIG_CHUNK_SIZE (200) data bytes.
 * @targets:  Firmware | NRF54 | Silabs | NRF52811
 * -------------------------------------------------------------------------- */
#define CMD_CONFIG_CHUNK               0x0042u

/* --------------------------------------------------------------------------
 * @opcode: 0x0043   @name: CMD_FIRMWARE_VERSION   @dir: host->device
 * @request:  [0x00][0x43]  (no payload)
 * @response: [0x00][0x43][major:1][minor:1][shaLen:1][sha:shaLen]
 *            [patch:1]?
 *            shaLen is the ASCII git/SHA byte count (0..40). Older firmware
 *            omits [patch]; hosts MUST treat a missing trailing byte as patch 0.
 *            Newer firmware always appends [patch] after the SHA so major.minor
 *            and shaLen stay at the same offsets for old hosts.
 * @errors:   none
 * @state:    ALWAYS PLAINTEXT (never encrypted) so version is readable pre-auth.
 * @limits:   -
 * @targets:  Firmware | NRF54 | Silabs | NRF52811
 * -------------------------------------------------------------------------- */
#define CMD_FIRMWARE_VERSION           0x0043u

/* --------------------------------------------------------------------------
 * @opcode: 0x0044   @name: CMD_READ_MSD   @dir: host->device
 * @request:  [0x00][0x44]  (no payload)
 * @response: [0x00][0x44][msd_bytes:16]  (manufacturer-specific data record).
 * @errors:   none
 * @state:    on Silabs this response is PLAINTEXT even with security enabled.
 * @limits:   16 data bytes.
 * @targets:  NRF54 | Silabs | NRF52811   (Firmware handles it but see repo)
 * -------------------------------------------------------------------------- */
#define CMD_READ_MSD                   0x0044u

/* --------------------------------------------------------------------------
 * @opcode: 0x0045   @name: CMD_CONFIG_CLEAR   @dir: host->device
 * @request:  [0x00][0x45]  (no payload)
 * @response: [0x00][0x45] on success. See below for refusal frames.
 * @errors:   [0xFF][0x45] if storage erase fails or config is read-only
 *            (ManufacturerData.firmware_flags CONFIG_READ_ONLY, SECTION 11.7).
 *            [0xFF][0x45][0x01][0x00] OD_ERR_CONFIG_WRITE_BUSY at commit
 *            (SECTION 4g).
 * @state:    session required when security enabled. See SECTION 4g for
 *            commit and PRELOAD arm rules.
 * @limits:   -
 * @targets:  Firmware | NRF54 | Silabs      (NOT NRF52811)
 * -------------------------------------------------------------------------- */
#define CMD_CONFIG_CLEAR               0x0045u

/* --------------------------------------------------------------------------
 * @opcode: 0x0046   @name: CMD_READ_IDENT   @dir: host->device
 * @request:  [0x00][0x46]  (no payload)
 * @response: [0x00][0x46][proto_minor:1][fw_target:1][display_count:1]
 *            then display_count repetitions of the 7-byte per-display record:
 *              [panel_ic_type:2 LE][pixel_width:2 LE][pixel_height:2 LE][color_scheme:1]
 *            proto_minor = the implemented revision: the highest protocol
 *                          minor whose every MUST applicable to the
 *                          features this firmware has is met. The imported
 *                          OD_PROTOCOL_VERSION_MINOR is an upper bound.
 *                          >= OD_STANDARD_PROTO_MINOR (9) also states that the
 *                          display conforms to the standard (SECTION 11);
 *            Firmware with proto_minor >= 11 meets the Unreleased rules.
 *            fw_target   = OD_IDENT_TARGET_* (which firmware family answers);
 *                          0x80 THIRD_PARTY = not OpenDisplay firmware, which
 *                          sends board_len 0 (SECTION 11.7);
 *            the per-display fields carry the SAME values/enums as the
 *            DisplayConfig (0x20) fields of the same names
 *            (opendisplay_structs.h). display_count = 0 is valid: the device
 *            is reachable but has no display configured (e.g. straight after
 *            an OTA onto the config-driven driver, before drive data is
 *            written).
 * @errors:   [0xFF][0x46] only on internal read failure; an EMPTY config is
 *            NOT an error (see display_count = 0 above).
 * @state:    PLAINTEXT, like 0x43/0x50 (and 0x44 on Silabs): identity is
 *            needed precisely when the host does not yet know what it is
 *            talking to, and it carries no secrets. Never auth-gated.
 * @purpose:  lets a host pick the right panel-database (panels.yaml) entry for
 *            a device it has never seen. Sources differ by target: Silabs
 *            answers from its stored config (0x20); targets with factory
 *            provisioning (e.g. Solum tags, UICR CUSTOMER data on nRF) answer
 *            from factory data, which is the actual point -- those devices
 *            know their panel before any config is ever written.
 *            3.0 TAIL (after the records; a reader that stops at
 *            5 + count*7 ignores it, and a 2.x device simply ends there):
 *              [flags:1][max_config:2 LE][max_seq_steps:2 LE][escapes:1]
 *            flags   = OD_IDENT_FLAG_* below;
 *            max_config    = largest config CONFIG_WRITE accepts, in bytes
 *                            (min of the stored-config cap and the chunked
 *                            transfer ceiling MAX_CONFIG_CHUNKS*CONFIG_CHUNK_SIZE);
 *            max_seq_steps = most steps one drive sequence may have;
 *            escapes = OD_IDENT_ESC_* drive-sequence escapes compiled in
 *                      beyond the base set.
 *            then (2.6):
 *              [board_len:1][board:board_len]
 *            board = the release board this image was built for, ASCII
 *                    [a-z0-9_-], exactly the release manifest's boards[].board
 *                    (e.g. "s3-n32r8-extuart", "xiao_nrf52840", "bg22"). A
 *                    debug build reports the release board of the same
 *                    hardware. board_len 0 = not a release board (DIY build);
 *                    board_len <= OD_IDENT_BOARD_MAX. Absent on older 3.0
 *                    firmware: a reply ending after escapes means unknown.
 *            Further bytes may follow in later versions: read by length.
 * @limits:   max 4 displays -> response <= 5 + 4*7 + 6 + 1 + 32 = 72 bytes;
 *            fits one frame.
 * @targets:  every 3.0 target (Firmware_Unified); Silabs 2.3+
 * @since:    2.3 (DRIVER_MIGRATION.md Rev 2, review point R8); tail 3.0
 * -------------------------------------------------------------------------- */
#define CMD_READ_IDENT                 0x0046u

/* CMD_READ_IDENT fw_target values (response byte 3): one per MCU family. */
#define OD_IDENT_TARGET_ESP32          0x01u
#define OD_IDENT_TARGET_FIRMWARE       OD_IDENT_TARGET_ESP32   /* 2.x name ("Firmware" repo) */
#define OD_IDENT_TARGET_NRF54          0x02u
#define OD_IDENT_TARGET_SILABS         0x03u   /* EFR32BG22 */
#define OD_IDENT_TARGET_NRF52811       0x04u
#define OD_IDENT_TARGET_NRF52840       0x05u   /* @since 3.0; 2.x nRF52840 builds answered 0x01 */
#define OD_IDENT_TARGET_TELINK         0x06u   /* Telink TLSR825x (@since 2.9) */
#define OD_IDENT_TARGET_THIRD_PARTY    0x80u   /* not OpenDisplay firmware: the vendor is
                                                * ManufacturerData.manufacturer_id; derive no
                                                * protocol behaviour from 0x0043 (@since 2.9) */

/* CMD_READ_IDENT tail: flags byte. */
#define OD_IDENT_FLAG_CONFIG_DRIVEN    0x01u   /* panels are driven from drive packets 0xAE-0xB1 */
#define OD_IDENT_FLAG_NEEDS_MIGRATION  0x02u   /* a configured display cannot be drawn: no drive
                                                * packets, or mode 0 breaks the mode-0 rule */
#define OD_IDENT_FLAG_BUILTIN_DRIVER   0x04u   /* a display is driven by a native controller
                                                * driver selected by config packet 0xB3 */
#define OD_IDENT_FLAG_SEC_V2           0x08u   /* SEC2 module present (every 3.x build) (@since 2.8) */
#define OD_IDENT_FLAG_CLAIMED          0x10u   /* SEC2 state CLAIMED or LOCKED (@since 2.8) */
#define OD_IDENT_FLAG_CLAIM_MODE       0x20u   /* in claim mode (@since 2.8) */
#define OD_IDENT_FLAG_LEGACY_SECRETS   0x40u   /* as OD_SEC2_SFLAG_LEGACY_SECRETS (@since 2.8) */

/* CMD_READ_IDENT tail: longest board name after board_len. */
#define OD_IDENT_BOARD_MAX             32u

/* CMD_READ_IDENT tail: escapes byte. */
#define OD_IDENT_ESC_WINDOW            0x01u   /* drive-sequence escape 0x0C WINDOW */
#define OD_IDENT_ESC_FILL              0x02u   /* drive-sequence escape 0x0D FILL */

/* --------------------------------------------------------------------------
 * IMAGE STORE + ACTION FAMILY  (0x0047 .. 0x004D)            @since 2.4
 *
 * Seven opcodes over two device-local subsystems:
 *   - an IMAGE STORE: numbered slots of panel-ready frames, so an image can
 *     be uploaded once and shown later -- by command (0x004B) or by an
 *     action -- with no host connected. Raw slots in flash (external SPI
 *     NOR, or a partition of the chip's own flash) or (2.10) files on an SD
 *     card; as many slots as fit, up to 240 or the build's lower limit
 *     (2.10; raw slots stopped at 32 before). A device has ONE store;
 *     0x0047 says which kind;
 *   - an ACTION TABLE: config packet 0xB2 (ActionEntryHead/ActionStep in
 *     opendisplay_structs.h), trigger -> effect sequences the device runs
 *     locally. 0x004C/0x004D observe and exercise it.
 * Rules shared by all seven:
 *   - FRAMING is the ordinary [status][echo][data...], status RESP_ACK (0x00)
 *     or RESP_NACK (0xFF). There is NO error-code namespace: every NACK is the
 *     bare frame listed in its block, and the device reports no reason.
 *   - GATING is the ordinary session gate: with encryption enabled an
 *     unauthenticated caller gets RESP_AUTH_REQUIRED. None is plaintext-exempt.
 *   - A target without the store does not route 0x0047-0x004B. The
 *     unknown-opcode reply is [0xFF][cmd_lo] from Firmware_Unified 3.3.2,
 *     silence before. Detect the store with CMD_FLASH_INFO (0x0047).
 *     A build without an action runner may also NACK 0x004C and 0x004D.
 *     Handle session / gate refusals first: store presence is unknown;
 *     authenticate and probe again when admitted. [0x00][0x47] with at
 *     least 10 data bytes means present. Only an admitted bare
 *     [0xFF][0x47] or a timeout means absent.
 *   - ERASE, DISPLAY and PRELOAD slot indices are 0-based and < slot_count
 *     from 0x0047, within 0x00-0xEF. 0xF0-0xFF are reserved so slot ACKs
 *     stay clear of plaintext session statuses 0xFE and 0xFF. The LIST
 *     cursor, ERASE_ALL (0xFF) and PRELOAD disarm (0xFF) are exempt.
 *     ERASE and DISPLAY ACKs and PRELOAD arm ACKs echo the index:
 *     [0x00][cmd_lo][index]. The PRELOAD disarm ACK is [0x00][0x4A].
 *     Application NACKs are [0xFF][cmd_lo]; gate refusals have 3 bytes.
 *     A host also treats legacy ERASE and DISPLAY [0xFF][cmd_lo][index]
 *     refusals as failures. Index 0 is indistinguishable from SEC2 code 0x00.
 *   - DIGEST = CRC-32/ISO-HDLC (zlib.crc32: reflected poly 0xEDB88320, init
 *     and xorout 0xFFFFFFFF) over the slot's stored payload: the UNCOMPRESSED
 *     panel-ready frame (the device stores after inflating), so a host can
 *     predict it before uploading.
 * Targets with a store: efr32bg22-slc and nordic-zephyr nRF52840 (raw
 * slots in SPI NOR), esp32-idf (raw slots in its own flash, or an SD card).
 *
 * CARD STORE (OD_FLASH_BACKEND_SD_CARD)                           @since 2.10
 * Same commands and bytes as a raw-slot store; a slot is a file on the card.
 *   - WHICH STORE: the card when the config has an active SD FlashConfig
 *     record (opendisplay_structs.h), else the build's raw-slot store. Never
 *     both, and no command names a store. A configured card that is missing
 *     does not fall back to raw slots: the store reads not mounted.
 *     Conflicting qualifying SD records tied at the lowest instance also
 *     report an unmounted card store, without driving the socket pins.
 *   - CARD: FAT16 or FAT32, with an MBR or no partition table. exFAT and GPT
 *     cards are not usable. Every name is 8.3.
 *   - FILE: slot N is /OD/NNN.ODF, NNN = N as three decimal digits, 000..239.
 *     Little-endian; OD_ODF_HEADER_SIZE (24) header bytes, then the frame:
 *       [0]  magic:4        4F 44 46 31 ("ODF1", OD_ODF_MAGIC)
 *       [4]  pixel_width:2  [6]  pixel_height:2
 *       [8]  part_width:2   [10] part_stride:2
 *       [12] color_scheme   [13] frame_split   [14] frame_scan
 *       [15] plane_invert   [16] pixel_pack    [17] row_order
 *       [18] code_map       [19] zero (written 0, not checked)
 *       [20] crc:4          DIGEST of the payload
 *       [24] payload        one frame: the bytes of a mode-0 upload after
 *                           inflating (SECTION 11.5)
 *     Bytes 4..17 are display 0's DisplayConfig fields of those names, with
 *     part_width and part_stride as EFFECTIVE values: with HALVES, a
 *     part_width of 0 is written as pixel_width / 2 and a part_stride of 0
 *     as that part_width; without HALVES both are 0. code_map is the
 *     EFFECTIVE map of SECTION 11.6 for BWRY (colour -> code) and GRAY4
 *     (level -> code), two bits per code: the code for value 0 in bits 1:0,
 *     value 1 in bits 3:2, value 2 in bits 5:4, value 3 in bits 7:6
 *     (identity = 0xE4). Every other scheme writes 0x00.
 *   - A file FITS when the magic matches, bytes 4..18 equal the ones the
 *     device would write and the file length is 24 + the frame size the
 *     device's own full-frame START expects. No file = FREE; a file that
 *     fits = VALID (digest = the crc field); any other file = BAD. The
 *     payload is checked against crc when it is displayed, not when it is
 *     listed (a raw-slot store does not check it at display). A BAD file is
 *     never displayed.
 *   - STORED UPLOAD: at the START that took the arm the device deletes the
 *     slot's file, creates the new one and reserves its full length, all
 *     before it answers the START; if any step fails the START is refused
 *     (CMD_FLASH_PRELOAD). The frame is written as it arrives and the
 *     header last; 0x73 follows only once the file is closed. A transfer
 *     that fails or is aborted deletes the file. If deletion succeeds,
 *     the slot reads FREE; otherwise whatever remains reads by the FITS
 *     rule. After power loss or a card pulled mid-upload, a partial file
 *     reads BAD by FITS and an absent file reads FREE.
 *   - The device deletes a slot's file only on CMD_FLASH_ERASE, at the START
 *     of an upload armed for that slot and when it fails or is aborted
 *     (STORED UPLOAD). Config commits obey SECTION 4g. Other files stay.
 *     Files that no longer fit read BAD. Factory reset deletes
 *     every /OD/NNN.ODF, as FLASH_ERASE_ALL does, and then /OD if empty.
 *     Unclaim deletes nothing. A card that is not inserted at a factory
 *     reset keeps its images. The device never formats a card and never
 *     touches other files.
 *   - A card is removable and NOT encrypted: whoever holds it can read or
 *     replace the images. The device opens it afresh for each command, so
 *     every reply describes the card in the socket at that moment; only
 *     while an upload is being stored does it stay open, from that START to
 *     the end of the transfer. It may be written on a PC, with the names
 *     and layout above.
 * -------------------------------------------------------------------------- */

/* --------------------------------------------------------------------------
 * @opcode: 0x0047   @name: CMD_FLASH_INFO   @dir: host->device
 * @request:  [0x00][0x47]  (no payload; extra bytes ignored)
 * @response: [0x00][0x47][mounted:1][slot_count:1][slot_stride:4 LE][capacity:4 LE]
 *            (Fixed data layout: FlashInfoResponse, opendisplay_structs.h)
 *            Accept 12 bytes or more. Byte 12, if present, is the backend
 *            kind (@since 2.10); ignore further bytes.
 *              mounted     = 1 when the store is usable, 0 otherwise (no
 *                            flash fitted / probe failed / payload does not fit).
 *              slot_count  = number of slots: as many as fit, at most
 *                            OD_FLASH_SLOT_COUNT_MAX (240) (2.10; before it
 *                            at most OD_FLASH_MAX_SLOTS, 32). A firmware
 *                            build MAY set a lower limit of its own (a
 *                            RAM-constrained target); a build that has one
 *                            MUST cap slot_count at it, however many slots
 *                            the flash could hold. The limit is at least 1
 *                            and is not reported separately: a host takes
 *                            the slot range from slot_count, never from
 *                            capacity / slot_stride.
 *              slot_stride = bytes per slot, a whole number of 4 KiB sectors;
 *                            includes the store's slot header: 32 bytes on
 *                            efr32bg22-slc and esp32-idf, 256 on nRF52840.
 *                            The largest storable frame is slot_stride minus
 *                            that header; a host takes "the display's frame
 *                            fits" from the device accepting the upload, not
 *                            from arithmetic.
 *              capacity    = flash part size in bytes.
 *                            (esp32-idf raw slots: the partition's size.)
 *              backend     = absent: raw slots; OD_FLASH_BACKEND_SD_CARD
 *                            (1): card. Other values: unknown store kind,
 *                            store present. Card: mounted = 1 when it can
 *                            be read and written and slot_count is at least 1
 *                            (from the volume's size, not its free space);
 *                            a socket with no usable card reports
 *                            mounted = 0, still with the backend byte.
 *                            slot_stride = frame size + 32, rounded up to
 *                            4096: a sizing unit, the file is 24 + frame
 *                            size. capacity = volume size in bytes,
 *                            0xFFFFFFFF if larger. slot_count
 *                            = volume size / slot_stride, at most 240: the
 *                            ADDRESSABLE range. FAT allocation and other
 *                            files can fill the volume first; a START that
 *                            then finds no room is refused
 *                            (OD_ERR_STORE_FAILED).
 *            When mounted = 0, slot_count, slot_stride and capacity are 0
 *            (2.10). LIST, ERASE, DISPLAY and PRELOAD arm requests fail;
 *            PRELOAD disarm is accepted.
 * @errors:   none -- always ACKs, including with no flash fitted.
 * @state:    the raw store is sized for the current display geometry. A
 *            change in width, height or colour scheme reformats it at the
 *            next mount, dropping every slot. Firmware records a format
 *            discriminator in the superblock and reformats pre-2.10 raw
 *            stores at first mount. Reformatting is restart-safe: invalidate
 *            the superblock, clear slot headers, then write the new
 *            superblock last. Every raw backend drops slots whose replay
 *            identity no longer matches bytes 4..18 of the ODF format for
 *            the current display (including frame layout and code map).
 *            A config commit remounts the raw store (SECTION 4g).
 *            Committed card files stay. INFO, LIST, ERASE and DISPLAY use
 *            their normal mounted and busy rules without changing arms.
 * @targets:  Unified (esp32-idf, nordic-zephyr nRF52840, efr32bg22-slc)
 * @since:    2.4
 * -------------------------------------------------------------------------- */
#define CMD_FLASH_INFO                 0x0047u

/* --------------------------------------------------------------------------
 * @opcode: 0x0048   @name: CMD_FLASH_LIST   @dir: host->device
 * @request:  [0x00][0x48]  or  [0x00][0x48][start:1]  (start @since 2.10)
 *            start = first slot to list; absent = 0. Firmware older than
 *            2.10 ignores it and lists from slot 0. Further bytes are ignored.
 * @response: [0x00][0x48][count:1] then count x 6-byte FlashSlotRecord:
 *              [index:1][state:1][digest:4 LE]
 *            Records are slots start, start+1, ... in order, each with its
 *            own index. count = slot_count - start, at most
 *            OD_FLASH_MAX_SLOTS (32) and 0 when start >= slot_count; a read
 *            failure mid-walk TRUNCATES the list. A full page occupies one
 *            195-byte frame. BLE requires an ATT MTU of at least 198 for
 *            plaintext or 215 for a SEC2-sealed full page. Both include the
 *            3-byte ATT notification header; SEC2 adds 17 bytes.
 *            A host whose negotiated ATT MTU is below 198 (215 with SEC2)
 *            cannot read a full LIST page over BLE; the device does not
 *            shorten pages.
 *            PAGING (2.10: any store may have over 32 slots): take slot_count
 *            from 0x0047 and advance start by 32 until the next start is
 *            >= slot_count. A page with fewer than min(32, slot_count -
 *            start) records when start < slot_count is a read failure.
 *              state  = FlashSlotState (opendisplay_structs.h): 0xFF FREE,
 *                       0xFE WRITING (torn/aborted write, reusable as free),
 *                       0xFC VALID, 0x00 BAD. Only VALID can be displayed.
 *                       A card store reports only FREE, VALID and BAD; BAD =
 *                       the slot holds a file that does not fit this display.
 *              digest = see DIGEST in the family banner; meaningful ONLY for
 *                       VALID. A FREE slot reports 0x00000000, a WRITING slot
 *                       0xFFFFFFFF.
 * @errors:   [0xFF][0x48] when the store is not mounted (card store: no
 *            usable card), or while an upload is being stored (2.10: on
 *            every target; before it efr32bg22-slc listed).
 * @targets:  Unified (esp32-idf, nordic-zephyr nRF52840, efr32bg22-slc)
 * @since:    2.4
 * -------------------------------------------------------------------------- */
#define CMD_FLASH_LIST                 0x0048u

/* --------------------------------------------------------------------------
 * @opcode: 0x0049   @name: CMD_FLASH_ERASE   @dir: host->device
 * @request:  [0x00][0x49][index:1]   index = FLASH_ERASE_ALL (0xFF) erases
 *            every slot.
 * @response: [0x00][0x49][index:1]
 *            Card store: deletes the slot's file whatever it holds (a FREE
 *            slot ACKs); FLASH_ERASE_ALL deletes every /OD/NNN.ODF.
 * @errors:   [0xFF][0x49] on every refusal: empty payload, store not
 *            mounted, invalid slot index, stored upload in progress, or
 *            erase or file deletion failure.
 *            For legacy refusals, see the image-store family banner.
 * @timing:   BLOCKING. Raw single-slot ERASE erases the full stride.
 *            From INFO, wait max(10 s, slot_stride/4096 x 0.4 s + 20 s).
 *            Raw FLASH_ERASE_ALL erases one 4 KiB header sector per slot.
 *            From INFO, wait slot_count x 0.4 s + 20 s (96 s of erase
 *            time at 240 slots, plus 20 s overhead).
 *            Factory reset erases every slot of the raw store, headers
 *            and payloads, even when unmounted; the superblock may stay.
 *            Unclaim leaves the store untouched. Size the card ACK
 *            timeout for file deletion latency. On partial failure,
 *            earlier slots stay erased.
 * @collision: the ERASE_ALL ACK [0x00][0x49][0xFF] also matches the legacy
 *            plaintext decrypt refusal. A host that cannot tell which
 *            applies should confirm with CMD_FLASH_LIST. SEC2 seals the ACK
 *            on a live BLE session and uses SECTION 10 for record refusals.
 * @targets:  Unified (esp32-idf, nordic-zephyr nRF52840, efr32bg22-slc)
 * @since:    2.4
 * -------------------------------------------------------------------------- */
#define CMD_FLASH_ERASE                0x0049u

/* CMD_FLASH_ERASE index sentinel (request byte 2). */
#define FLASH_ERASE_ALL                0xFFu

/* Most records in one CMD_FLASH_LIST reply, which keeps the reply inside one
 * frame (3 + 32*6 = 195 bytes). Before 2.10 also the slot ceiling. */
#define OD_FLASH_MAX_SLOTS             32u

/* Slot ceiling of every store (@since 2.10): indices 0x00-0xEF. 0xF0-0xFF are
 * never slots, keeping slot ACKs clear of plaintext session statuses 0xFE
 * and 0xFF. ERASE_ALL and PRELOAD disarm use 0xFF. A store has as many
 * slots as fit, up to this or the build's own lower limit (see 0x0047
 * slot_count). */
#define OD_FLASH_SLOT_COUNT_MAX        240u

/* CMD_FLASH_INFO backend byte (reply byte 12), sent only by an SD-card store:
 * files on a removable card, not encrypted. Absent = raw slots. @since 2.10 */
#define OD_FLASH_BACKEND_SD_CARD       1u

/* Stored image file /OD/NNN.ODF (family banner, CARD STORE). The magic is
 * the file bytes 4F 44 46 31, "ODF1", read little-endian. @since 2.10 */
#define OD_ODF_MAGIC                   0x3146444Fu
#define OD_ODF_HEADER_SIZE             24u

/* --------------------------------------------------------------------------
 * @opcode: 0x004A   @name: CMD_FLASH_PRELOAD   @dir: host->device
 * @request:  [0x00][0x4A][slot:1]   0xFF disarms (@since 2.10).
 * @response: [0x00][0x4A][slot:1]   slot armed.
 *            [0x00][0x4A]           disarm ACK.
 * @errors:   [0xFF][0x4A] for an empty payload, or an arm request with an
 *            invalid slot index or no mounted store.
 * @state:    ARMS a one-shot divert on the requesting connection instance
 *            (a reconnect is a new connection even on a reused handle).
 *            Its next full-frame START with a valid arm writes to the slot
 *            instead of the panel. DATA and END carry the frame;
 *            compression is allowed and the inflated frame is stored.
 *            Slot 0xFF disarms this instance, even with no pending arm or
 *            no mounted store. It also probes for disarm support.
 *            After an arm ACK or an arm request with an unconfirmed
 *            outcome (including a lost ACK), require confirmed disarm or
 *            legacy recovery before any panel START. Disarm is confirmed
 *            by [0x00][0x4A] after unsealing, if applicable. An admitted
 *            disarm NACK means pre-2.10 firmware or no store. A gate
 *            refusal or lost reply leaves arm state unknown. Disconnect
 *            and reconnect to clear the arm on 2.10 and efr32bg22-slc.
 *            On old nordic-zephyr only a full START (which stores) or a
 *            transfer abort spends it.
 *            Full-frame START decision order (Direct 0x0070 and PIPE
 *            0x0080), after dispatcher and session gates:
 *              1. Classify. Direct is always full-frame. For PIPE, check
 *                 origin, version and flags byte. An origin refusal
 *                 (including LAN) leaves the in-flight transfer alone.
 *                 An unknown version or missing flags byte aborts it
 *                 outside the full-frame order. Classify by bit 1 of
 *                 flags. Partial and unclassified STARTs leave arms alone.
 *              2. Take this connection's pending arm, valid or invalidated.
 *              3. Abort any in-flight transfer. The abort touches no arms.
 *              4. Validate the rest, including length and unknown flag
 *                 bits. If validation fails, give its normal refusal.
 *              5. If the arm taken was invalidated, refuse with
 *                 OD_ERR_STORE_FAILED and start nothing. For a valid arm,
 *                 open the slot before the START reply and refuse with
 *                 the same error if opening fails. With no arm, proceed
 *                 with the panel START.
 *            A commit under SECTION 4g invalidates pending arms. A taken
 *            arm is spent even if START is refused. Disarm and disconnect
 *            clear either kind of pending arm. A new successful PRELOAD
 *            replaces it. A refused PRELOAD leaves any pending arm
 *            unchanged. Transfer aborts, partial writes, 0x0085 and
 *            device-initiated displays leave pending arms untouched.
 *              - A START that opens the slot erases its old content,
 *                even if the upload then fails.
 *              - A DATA or END refusal before completion (e.g. a short
 *                stream or inflate error) ends the upload without a commit
 *                or 0x73 / 0x74. Plain Direct DATA clips excess bytes.
 *                A card store cleans up as described under STORED UPLOAD.
 *              - After END is accepted, a completion notification reports
 *                the STORE: RESP_DIRECT_WRITE_REFRESH_SUCCESS (0x73) = slot
 *                committed VALID (card store: file written and closed);
 *                RESP_DIRECT_WRITE_REFRESH_TIMEOUT (0x74) = it did not
 *                (the commit failed: a flash, card write or close error). The
 *                slot then reads FREE or WRITING on raw slots. On a card,
 *                see the STORED UPLOAD cleanup rule. The slot can be reused.
 *              - No 0x73 / 0x74 by the completion timeout leaves the
 *                outcome unknown. Confirm slot state and digest with LIST.
 *                [0xFF][0x72] after [0x00][0x72] (Direct) or [0xFF][0x82]
 *                after [0x00][0x82] (PIPE) reports failure.
 *              - When opening a card slot fails, CMD_FLASH_INFO tells a
 *                missing card (mounted = 0) from a full or failing one
 *                (mounted = 1).
 *              - A host disables every automatic retry and fallback for
 *                a stored upload, including PIPE to Direct and compressed
 *                to uncompressed. Stop on a refused, lost or malformed
 *                START reply. The arm may be spent and another START
 *                could draw on the panel. Begin any retry with PRELOAD.
 *              - Serialize PRELOAD and its intended full START on the same
 *                connection: wait for the matching arm ACK and allow no
 *                intervening full START or PRELOAD. After a known config
 *                write or clear, send a fresh PRELOAD and wait for its ACK
 *                before the stored START.
 *            The slot records the configured panel width, height and
 *            colour scheme, which 0x004B later checks.
 * @timing:   An armed Direct or PIPE START blocks for one full slot erase
 *            or one card file reservation before it replies. From INFO,
 *            wait max(10 s, slot_stride/4096 x 0.4 s + 20 s). The budget
 *            covers raw erase or card f_lseek and handler overhead.
 *            Allow 130 s after the END ACK for store completion. Commit
 *            writes the slot header or writes the file header and closes
 *            the file.
 * @targets:  Unified (esp32-idf, nordic-zephyr nRF52840, efr32bg22-slc)
 * @since:    2.4
 * -------------------------------------------------------------------------- */
#define CMD_FLASH_PRELOAD              0x004Au

/* --------------------------------------------------------------------------
 * @opcode: 0x004B   @name: CMD_FLASH_DISPLAY   @dir: host->device
 * @request:  [0x00][0x4B][slot:1]
 * @response: [0x00][0x4B][slot:1]   ACCEPTED and queued -- sent BEFORE the
 *            refresh starts. A full refresh (10-20 s and more) runs afterwards
 *            from the device's main loop. NO completion notification follows,
 *            and a failure during that refresh is not reported.
 * @errors:   [0xFF][0x4B] on every refusal: empty payload, invalid slot
 *            index, slot not VALID, slot recorded for another display
 *            geometry or colour scheme, no display configured, or a
 *            transfer in progress. Card store: a missing or BAD file,
 *            or no usable card, is also refused.
 *            For legacy refusals, see the image-store family banner.
 * @state:    one pending display at a time: a second request before the queued
 *            one starts replaces it. The display effect of an action (0xB2
 *            OD_ACTION_EFF_DISPLAY_SLOT) goes through the same queue.
 * @targets:  Unified (esp32-idf, nordic-zephyr nRF52840, efr32bg22-slc)
 * @since:    2.4
 * -------------------------------------------------------------------------- */
#define CMD_FLASH_DISPLAY              0x004Bu

/* --------------------------------------------------------------------------
 * @opcode: 0x004C   @name: CMD_ACTION_INFO   @dir: host->device
 * @request:  [0x00][0x4C]  (no payload)
 * @response: [0x00][0x4C][entries:1][active:1][inactive:1][rejected:1]
 *                        [last_trigger:1][fire_count:1][last_temp_c:1][tables:1]
 *            (10 bytes; data layout = ActionInfoResponse, opendisplay_structs.h;
 *            2.4 firmware sent 9, without `tables`)
 *              entries      = structurally valid entries loaded from the table.
 *              active       = valid entries whose trigger and every effect
 *                             this build supports.
 *              inactive     = valid entries with an unsupported trigger
 *                             or effect.
 *            These 8-bit value-support counts wrap modulo 256. Enable
 *            flags and matching do not affect them. To probe one value,
 *            write the current config with only 0xB2 replaced by a table
 *            under 256 entries. Use known-supported values for everything
 *            else. Read 0x004C, then restore the original config. Both
 *            writes have normal config-write side effects: they reset
 *            action counters, held events, timers and slideshow state,
 *            invalidate pending PRELOAD arms when committed.
 *            They can also affect panel and store state. Run the probe
 *            only during a maintenance window with exclusive control of
 *            the device. A read-only display cannot use this probe.
 *              rejected     = malformed entries encountered. Skip an entry
 *                             only when its length safely locates the next
 *                             entry, otherwise stop (0xB2 rule 2).
 *              last_trigger = ActionTrigger that last started a sequence
 *                             (0 = none since boot / the last config write).
 *              fire_count   = sequences started, mod 256.
 *              last_temp_c  = latest temperature sample, int8 degrees C (0
 *                             before the first sample).
 *              tables       = number of 0xB2 packets in the config; only the
 *                             first runs.
 *            All counters reset on boot and on every config commit.
 * @errors:   [0xFF][0x4C] from a build without the action runner. A build
 *            with the runner ACKs once admitted by session and claim rules.
 *            With no table, only last_temp_c can be nonzero. Temperature
 *            polling updates it independently of the action table.
 * @state:    describes the FIRST 0xB2 packet only. A config carrying two runs
 *            the first and counts both in `tables` (see 0xB2 rule 1 in
 *            opendisplay_structs.h). Trigger entries for BUTTON_LONG count as
 *            inactive; temperature triggers fire on the edge and re-arm 3 C
 *            past it.
 * @targets:  Unified (esp32-idf, efr32bg22-slc)
 * @since:    2.4
 * -------------------------------------------------------------------------- */
#define CMD_ACTION_INFO                0x004Cu

/* --------------------------------------------------------------------------
 * @opcode: 0x004D   @name: CMD_ACTION_FIRE   @dir: host->device
 * @request:  [0x00][0x4D][host_id:1]   host_id optional; absent = 0.
 * @response: [0x00][0x4D][host_id:1]
 * @errors:   [0xFF][0x4D] from a build without the action runner. A build
 *            with the runner ACKs once admitted by session and claim rules.
 * @state:    Claim mode refuses FIRE at admission as for any gated
 *            command (SECTION 10, [0xFF][0x4D][0xFD]). An ACK means the
 *            HOST event with arg = host_id was recorded (held or started).
 *            See 0xB2 rules 4, 5 and 9 for matching, holding and claim
 *            entry. Use 0x004C (fire_count / last_trigger) to see whether
 *            a sequence started. A held FIRE survives host disconnect.
 *            host_id is one byte, so a HOST entry with trigger_arg >
 *            0x00FF can never fire.
 * @collision: hosts SHOULD use host_id 0x00..0xFD. The ACK for 0xFE matches
 *            the SEC2 plaintext auth refusal [0x00][0x4D][0xFE]. The ACK
 *            for 0xFF matches the legacy plaintext decrypt refusal.
 * @purpose:  exercise a table without the physical event it is written for.
 * @targets:  Unified (esp32-idf, efr32bg22-slc)
 * @since:    2.4
 * -------------------------------------------------------------------------- */
#define CMD_ACTION_FIRE                0x004Du

/* --------------------------------------------------------------------------
 * @opcode: 0x0050   @name: CMD_AUTHENTICATE   @dir: host->device
 * @request:  STEP 1 (request challenge):  [0x00][0x50][0x00]
 *            STEP 2 (prove key):          [0x00][0x50][client_nonce:16][mac:16]
 *              mac = AES-CMAC(master_key, server_nonce || client_nonce || device_id)
 * @response: STEP 1 challenge (23 bytes): [0x00][0x50][status:1][server_nonce:16][device_id:4]
 *              status = AUTH_STATUS_CHALLENGE (0x00) on success.
 *            STEP 2:  [0x00][0x50][AUTH_STATUS_SUCCESS] on match (session opens);
 *                     [0x00][0x50][AUTH_STATUS_FAILED]  on wrong key;
 *                     [0x00][0x50][AUTH_STATUS_*]       for the other states.
 * @errors:   AUTH_STATUS_NOT_CONFIG (no key set), AUTH_STATUS_RATE_LIMIT,
 *            AUTH_STATUS_ALREADY, AUTH_STATUS_ERROR.
 * @state:    STEP 2 must arrive within 30 s of the challenge or it is rejected.
 *            Rate limit: >=10 attempts within any 60 s window -> RATE_LIMIT.
 *            ALWAYS PLAINTEXT (this is how a session is bootstrapped).
 * @limits:   step-2 command is 34 bytes total (2 opcode + 16 + 16).
 * @targets:  Firmware | NRF54 | Silabs | NRF52811  (where security is enabled)
 * -------------------------------------------------------------------------- */
#define CMD_AUTHENTICATE               0x0050u

/* --------------------------------------------------------------------------
 * @opcode: 0x0051   @name: CMD_ENTER_DFU   @dir: host->device
 * @request:  [0x00][0x51]  (no payload)
 * @response: none on nRF (sets Nordic GPREGRET magic, jumps to bootloader,
 *            BLE drops). Silabs may ACK [0x00][0x51] before entering DFU.
 * @errors:   none
 * @state:    session required when security enabled.
 * @limits:   -
 * @targets:  NRF54 | Silabs | NRF52811   (nRF/Silabs bootloaders)
 * -------------------------------------------------------------------------- */
#define CMD_ENTER_DFU                  0x0051u

/* --------------------------------------------------------------------------
 * @opcode: 0x0052   @name: CMD_POWER_OFF   @dir: host->device
 * @request:  [0x00][0x52]  (bare). Any trailing payload is RESERVED and
 *            ignored today; senders SHOULD send none.
 * @response: FIRE-AND-FORGET (same acknowledgement model as CMD_DEEP_SLEEP
 *            0x0053):
 *              [0x00][0x52][0x00][0x00]  ACK is QUEUED on latch HW. The device
 *                                        allows up to 100 ms to flush it before
 *                                        cutting power. Treat transmit as
 *                                        "delivered" if the ACK is lost.
 *              [0xFF][0x52][0x00][0x00]  no power latch on this target.
 *              [0x00][0x52][0xFE]        SEC2 auth required (SECTION 10).
 * @errors:   NACK data[0] scoped to opcode 0x52 (OD_ERR_POWER_OFF_*, see
 *            SECTION 4d): 0x00 UNSUPPORTED (no power latch). A target that
 *            refuses 0x52 may still accept 0x53 deep sleep -- do not conflate
 *            "power-off unsupported" with "cannot sleep".
 * @state:    session required when security enabled. Cuts the power rail via
 *            the D-FF latch, or (3.0) the MOSFET latch by driving pwr_pin_2
 *            low; the device wakes ONLY on a physical button press (fresh cold
 *            boot). No timer, no wake interval -- power-off is absolute. On USB
 *            a MOSFET-latch board stays powered and parks in deep sleep.
 * @limits:   trailing payload reserved/ignored.
 * @targets:  Firmware (ESP32 with a D-FF or MOSFET power latch). All other
 *            targets (non-latch/mains ESP32, Silabs, nRF) send the four-byte
 *            UNSUPPORTED NACK above.
 * @since:    new in 2.1 -- splits the hard rail-cut out of CMD_DEEP_SLEEP so
 *            latch HW gets timed-wake sleep via 0x0053 and an explicit,
 *            capability-gated hard-off via 0x0052.
 * @changed:  opcode is 0x0052 -- swapped with CMD_DEEP_SLEEP within the
 *            (unreleased) 2.1 line so power-off takes the lower number. NOTE:
 *            0x0052 was CMD_DEEP_SLEEP in shipped firmware (PR #97); a peer
 *            still on the old mapping will hit deep-sleep here.
 * -------------------------------------------------------------------------- */
#define CMD_POWER_OFF                  0x0052u

/* --------------------------------------------------------------------------
 * @opcode: 0x0053   @name: CMD_DEEP_SLEEP   @dir: host->device
 * @request:  [0x00][0x53]                 -> sleep now, configured cadence.
 *            [0x00][0x53][seconds:2 BE]   -> sleep now; wake timer = seconds
 *                                            for THIS cycle only (one-shot,
 *                                            never persisted).
 *              - seconds is a BIG-ENDIAN uint16 (deliberate, documented
 *                exception to the LE payload default). Range 1..65535 s
 *                (~18.2 h; the wire width is the ceiling).
 *              - seconds == 0x0000 or empty payload = "no override" (use
 *                configured deep_sleep_time_seconds); NOT an error.
 *              - len == 1 is malformed -> logged, treated as no override
 *                (not rejected). Bytes beyond the 2 seconds bytes are ignored
 *                by firmware older than 2.7 (forward compatibility).
 *            EXTENDED (2.7), payload length >= OD_DEEP_SLEEP_EXT_LEN (12):
 *            [0x00][0x53][first:2 BE][ver:1][flags:1][cycle:4 LE][first32:4 LE]
 *              - first   = min(first32, 65535) when first32 != 0, so a pre-2.7
 *                          device (which reads only these two bytes) still
 *                          sleeps the right length, capped at 18.2 h.
 *              - ver     = OD_DEEP_SLEEP_EXT_VERSION (0x01). Any other value:
 *                          the tail is ignored and the request is the short
 *                          one-shot form above.
 *              - flags   bit0 OD_DEEP_SLEEP_FLAG_PERSIST; bits 1-7 RESERVED,
 *                          must be 0 (non-zero -> NACK 0x03). Bit1 is held
 *                          for a future "first32 is a unix time".
 *              - cycle   seconds between every wake AFTER the first one.
 *                          0 = keep the current cycle. Otherwise
 *                          OD_DEEP_SLEEP_MIN_SECONDS..OD_DEEP_SLEEP_MAX_SECONDS
 *                          (60 s .. 7 days); with PERSIST at most
 *                          OD_DEEP_SLEEP_PERSIST_MAX_SECONDS (65535, the
 *                          width of the stored field) and never 0.
 *              - first32 seconds until the first wake. 0 = use `first`; when
 *                          both are 0 the first sleep is one cycle long.
 *                          Same 60 s .. 7 days range. Out-of-range values in
 *                          the extended form are REFUSED (NACK 0x03), not
 *                          clamped as the short form's 60 s floor is.
 *            Without PERSIST the cycle is held in RTC memory: it survives deep
 *            sleep and is dropped by a reset, a power-off wake (RTC power-off
 *            boards), a config commit or the next extended 0x0053.
 *            With PERSIST, a cycle that differs from the stored
 *            deep_sleep_time_seconds is written to it (the stored config
 *            record is rewritten, as by a config write), so a later config
 *            read returns it; an equal cycle writes nothing. PERSIST is
 *            outside the config-write rules of SECTION 4g.
 * @response: SHORT FORMS: FIRE-AND-FORGET. ACK/NACK are OPTIONAL / best-effort;
 *            a sender MUST NOT expect, block on, or infer success/failure from
 *            any frame. The SUCCESS path emits NO frame: the device enters deep
 *            sleep and BLE drops -- treat disconnect/silence as "delivered".
 *            EXTENDED FORM (2.7): the device ACKs BEFORE it sleeps, then drops:
 *              [0x00][0x53][status:1][cycle:4 LE]
 *                status = OD_DEEP_SLEEP_CYCLE_RTC (0x00, held in RTC memory),
 *                         OD_DEEP_SLEEP_CYCLE_PERSISTED (0x01, written), or
 *                         OD_DEEP_SLEEP_CYCLE_UNCHANGED (0x02, PERSIST asked,
 *                         stored value already equal, nothing written);
 *                cycle  = the cycle now in force.
 *            The ACK is flushed with a bounded wait; on a slow link it can
 *            still be lost. A host that needs certainty reads the config
 *            (PERSIST) or watches the next wake. A 2-byte [0x00][0x53] ACK, or
 *            silence, means the target did not understand the tail (Silabs;
 *            firmware before 2.7) and treated the request as a short form.
 *              [0xFF][0x53][0x01][0x00]  deep sleep disabled in config.
 *              [0xFF][0x53][0x02][0x00]  mains-powered; refuses to sleep.
 *              [0xFF][0x53][0x03][0x00]  extended form: bad arguments.
 *              [0xFF][0x53][0x04][0x00]  extended form: PERSIST write failed.
 *              [0xFF][0x53][0x00][0x00]  unsupported target (nRF; may instead
 *                                        stay silent and log).
 *              [0x00][0x53][0xFE]        SEC2 auth required (SECTION 10).
 * @errors:   NACK data[0] scoped to opcode 0x53 (OD_ERR_DEEP_SLEEP_*, see
 *            SECTION 4c): 0x00 UNSUPPORTED, 0x01 DISABLED
 *            (deep_sleep_time_seconds == 0), 0x02 NOT_BATTERY (power_mode
 *            != 1), 0x03 BAD_ARGS, 0x04 PERSIST_FAILED. CRITICAL client rule:
 *            0x01-0x04 mean "rejected -- device still AWAKE and reachable,
 *            nothing changed"; ONLY 0x00 means the target lacks deep sleep.
 *            Never conflate them. The extended form cannot turn deep sleep on
 *            (0x01 still applies) or off (cycle 0 never persists).
 * @state:    session required when security enabled, for every form (PERSIST
 *            changes stored config, so it is never exempt, whatever
 *            SecurityConfig REWRITE_ALLOWED says). The short-form override is
 *            consumed at sleep entry; the next wake reverts to the cycle in
 *            force. An aborted sleep discards the first-sleep override but
 *            keeps an accepted cycle.
 * @limits:   short form [seconds:2 BE], ceiling 65535 s; extended form 60 s ..
 *            7 days (persisted cycle <= 65535 s). Recommended client-side
 *            floor >= 10 s for the short form (wake-storm guard). PERSIST
 *            costs one config-record write when the value changes: hosts
 *            should persist the usual cycle and send one-off gaps (night) as
 *            first32 rather than persisting twice a day.
 * @targets:  Firmware (ESP32: honors duration, incl. D-FF-latch HW -- target
 *            design, see @changed; reTerminal E1001/2/3 have no latch and
 *            already plain timer-sleep; extended form from Unified 3.x with
 *            2.7) | Silabs (ACKs [0x00][0x53], IGNORES payload, enters EM4
 *            with button/NFC wake only -- no timer) | nRF targets:
 *            unsupported. Hosts MUST NOT send the extended form to a target
 *            that does not answer it; a 2-byte ACK from Silabs means the
 *            device is now off until a button press.
 * @changed:  BREAKING vs shipped firmware -- opcode moved 0x0052 -> 0x0053
 *            (swapped with CMD_POWER_OFF within the unreleased 2.1 line). The
 *            [seconds:2 BE] payload shipped on 0x0052 (Firmware PR #97), so a
 *            peer still on 0x0052 will now hit CMD_POWER_OFF. Also target
 *            design: D-FF-latch ESP32 timer-sleeps (latch HELD) instead of
 *            powering off; the hard rail-cut is CMD_POWER_OFF (0x0052). The
 *            request/response byte layout is otherwise UNCHANGED.
 * @since:    [seconds:2 BE] one-shot payload shipped in-2.x on 0x0052 (Firmware
 *            PR #97); documented, moved to 0x0053, and error namespace added
 *            in 2.1. Extended form (cycle, PERSIST, ACK) in 2.7.
 * -------------------------------------------------------------------------- */
#define CMD_DEEP_SLEEP                 0x0053u

/* CMD_DEEP_SLEEP extended form (2.7): tail layout, flags, ranges, ACK status. */
#define OD_DEEP_SLEEP_EXT_LEN              12u      /* payload bytes after the opcode */
#define OD_DEEP_SLEEP_EXT_VERSION          0x01u
#define OD_DEEP_SLEEP_FLAG_PERSIST         0x01u    /* write cycle into stored config */
#define OD_DEEP_SLEEP_FLAG_RESERVED        0xFEu    /* must be 0; bit1 held for unix time */
#define OD_DEEP_SLEEP_MIN_SECONDS          60u
#define OD_DEEP_SLEEP_MAX_SECONDS          604800u  /* 7 days */
#define OD_DEEP_SLEEP_PERSIST_MAX_SECONDS  65535u   /* width of deep_sleep_time_seconds */
#define OD_DEEP_SLEEP_CYCLE_RTC            0x00u    /* ACK status: cycle held in RTC memory */
#define OD_DEEP_SLEEP_CYCLE_PERSISTED      0x01u    /* ACK status: cycle written to config */
#define OD_DEEP_SLEEP_CYCLE_UNCHANGED      0x02u    /* ACK status: stored cycle already equal */

/* --------------------------------------------------------------------------
 * @opcode: 0x0054   @name: CMD_SEC_STATUS   @dir: host->device
 * @request:  [0x00][0x54]  (no payload)
 * @response: [0x00][0x54][sec_ver:1][state:1][flags:1][window_s:2 LE][uid:8]
 *              [timeout_s:2 LE][dflags:1][renders_left:1]   (19 bytes)
 *            sec_ver      = OD_SEC2_VERSION;
 *            state        = OD_SEC2_STATE_*;
 *            flags        = OD_SEC2_SFLAG_*;
 *            window_s     = whole seconds left in claim mode, 0 outside it;
 *            uid          = the device identity bound into every transcript;
 *            timeout_s    = lifetime a session opened now gets;
 *            dflags       = OD_SEC2_DFLAG_*;
 *            renders_left = confirmation codes left in this claim-mode
 *                           session (3..0), 0 outside claim mode.
 * @errors:   [0xFF][0x54][0x00][err], err = OD_SEC_ERR_* (SECTION 4h).
 * @state:    ALWAYS PLAINTEXT and never gated. Unauthenticated, so advisory:
 *            a client uses it to pick its next step and never deletes a key
 *            because of it.
 * @targets:  Firmware_Unified 3.x (all targets)
 * @since:    2.8
 * -------------------------------------------------------------------------- */
#define CMD_SEC_STATUS                 0x0054u

/* --------------------------------------------------------------------------
 * @opcode: 0x0055   @name: CMD_SEC_CLAIM   @dir: host->device
 * @request:  [0x00][0x55][sub:1][frag:1][chunk...]   (fragmented, see below)
 *              sub 0x01 BEGIN   body [ver=OD_SEC2_VERSION][frag_max:1][Qc:64]  66 B
 *              sub 0x02 NONCE   body [Nc:16]                                   16 B
 *              sub 0x03 CONFIRM body [tag_c:16]                                16 B
 *              sub 0x04 ABORT   empty
 *              sub 0x05 EXIT    empty: leave claim mode without a key
 * @response: [0x00][0x55][sub:1][frag:1][chunk...], to the LAST fragment only:
 *              BEGIN   reply [dflags:1][Qd:64][Cd:16]          81 B
 *              NONCE   reply [Nd:16][W:28]                     44 B
 *              CONFIRM reply [tag_d:16][timeout_s:2 LE]        18 B
 *              ABORT / EXIT reply: one LAST fragment, no chunk. After the EXIT
 *              reply the device leaves claim mode and restarts, unclaimed.
 * @errors:   [0xFF][0x55][sub][err], err = OD_SEC_ERR_* (SECTION 4h); sub is
 *            0x00 when the request was too short to carry one.
 * @state:    PLAINTEXT, BLE only (WRONG_TRANSPORT over LAN). Allowed in claim
 *            mode (power-cycle gesture, or a fresh device's first boot);
 *            otherwise NOT_IN_CLAIM_MODE / ALREADY_CLAIMED / LOCKED. EXIT is
 *            accepted in claim mode from any peer.
 *            FRAGMENTS: frag bit 7 = LAST (OD_SEC2_FRAG_LAST), bits 0-6 = index
 *            0, 1, 2 ... in order; the body is the chunks concatenated and has
 *            a fixed length per sub (no length field). frag_max (20..244, the
 *            whole fragment frame incl. the 4 header bytes) is declared in
 *            BEGIN. Device->host: every non-LAST fragment carries exactly
 *            frag_max - 4 bytes. Host->device: any split, each non-LAST
 *            fragment >= 1 byte. No notification for a non-LAST fragment;
 *            5 s between fragments or the reassembly is dropped silently.
 *            Computations, timers and the confirmation code:
 *            Firmware_Unified docs/SECURITY_V2.md sections 3.3, 7 and 8.
 * @limits:   largest body 82 B; index 127 without LAST is MALFORMED.
 * @targets:  Firmware_Unified 3.x (all targets)
 * @since:    2.8
 * -------------------------------------------------------------------------- */
#define CMD_SEC_CLAIM                  0x0055u

/* --------------------------------------------------------------------------
 * @opcode: 0x0056   @name: CMD_SEC_AUTH   @dir: host->device
 * @request:  [0x00][0x56][sub:1][frag:1][chunk...]   (fragmented as 0x0055)
 *              sub 0x01 HELLO  body [ver=OD_SEC2_VERSION][frag_max:1][Qc:64][Nc:16]  82 B
 *              sub 0x02 FINISH body [tag_c:16]                                      16 B
 * @response: [0x00][0x56][sub:1][frag:1][chunk...]:
 *              HELLO  reply [dflags:1][Qd:64][Nd:16]           81 B
 *              FINISH reply [tag_d:16][timeout_s:2 LE]         18 B
 *            After FINISH a session is live on this connection: every frame
 *            in both directions is a sealed record (SECTION 10).
 * @errors:   [0xFF][0x56][sub][err], err = OD_SEC_ERR_* (SECTION 4h).
 * @state:    PLAINTEXT, BLE only, claimed device only (NOT_CLAIMED otherwise).
 *            Device key plus a fresh ECDH per session (forward secrecy):
 *            Firmware_Unified docs/SECURITY_V2.md section 9.
 * @targets:  Firmware_Unified 3.x (all targets)
 * @since:    2.8
 * -------------------------------------------------------------------------- */
#define CMD_SEC_AUTH                   0x0056u

/* --------------------------------------------------------------------------
 * @opcode: 0x0057   @name: CMD_SEC_KEY   @dir: host->device
 * @request:  SEALED ONLY (SECTION 10). Plaintext inside the record: [sub:1][body]
 *              sub 0x01 ROTATE          empty
 *              sub 0x02 ROTATE_CONFIRM  [tag:16]
 *              sub 0x03 UNCLAIM         [0xA5][0x5A]  (guard bytes)
 * @response: sealed; inside: [0x00][0x57][sub][body]
 *              ROTATE reply [K_new:16]; ROTATE_CONFIRM / UNCLAIM reply empty.
 * @errors:   sealed [0xFF][0x57][sub][err], err = OD_SEC_ERR_* (SECTION 4h).
 * @state:    BLE only, claimed device with a live session. The device does the
 *            work and persists first, then replies. A lost ROTATE reply leaves
 *            the old key in force; the pending key dies with the session.
 *            UNCLAIM scrubs the secrets and the key. It keeps stored
 *            images. Firmware_Unified docs/SECURITY_V2.md section 11.
 * @targets:  Firmware_Unified 3.x (all targets)
 * @since:    2.8
 * -------------------------------------------------------------------------- */
#define CMD_SEC_KEY                    0x0057u

/* SEC2 shared values (Firmware_Unified docs/SECURITY_V2.md sections 3-11). */
#define OD_SEC2_VERSION                0x02u   /* sec_ver in SEC_STATUS; ver in BEGIN / HELLO */
#define OD_SEC2_STATUS_LEN             19u     /* SEC_STATUS response, whole frame */
#define OD_SEC2_FRAG_LAST              0x80u   /* frag byte bit 7; bits 0-6 = index */

/* SEC_STATUS state byte. */
#define OD_SEC2_STATE_UNCLAIMED        0u
#define OD_SEC2_STATE_CLAIM_PENDING    1u      /* a claim started on this connection, not confirmed */
#define OD_SEC2_STATE_CLAIMED          2u
#define OD_SEC2_STATE_LOCKED           3u      /* key unreadable with evidence of a claim: factory reset */

/* SEC_STATUS flags byte. */
#define OD_SEC2_SFLAG_CLAIM_MODE       0x01u
#define OD_SEC2_SFLAG_SESSION_ACTIVE   0x02u   /* on this connection */
#define OD_SEC2_SFLAG_RESET_PENDING    0x04u
#define OD_SEC2_SFLAG_LEGACY_SECRETS   0x08u   /* unclaimed, stored config holds 2.x secrets */
#define OD_SEC2_SFLAG_ROTATION_SUGGESTED 0x10u /* key migrated from 2.x */
#define OD_SEC2_SFLAG_CLAIM_MODE_FRESH 0x20u   /* claim mode of a new device, not the gesture */
#define OD_SEC2_SFLAG_CONFIG_LOCKED    0x40u

/* dflags: device capability byte, in SEC_STATUS and every transcript. */
#define OD_SEC2_DFLAG_HAS_PANEL        0x01u
#define OD_SEC2_DFLAG_HAS_RESET_PIN    0x02u
#define OD_SEC2_DFLAG_KEY_LEGACY       0x04u   /* key migrated from 2.x; always 0 in a claim */
#define OD_SEC2_DFLAG_CLAIM_MODE_FRESH 0x08u

/* Sub-opcodes. */
#define OD_SEC2_CLAIM_BEGIN            0x01u
#define OD_SEC2_CLAIM_NONCE            0x02u
#define OD_SEC2_CLAIM_CONFIRM          0x03u
#define OD_SEC2_CLAIM_ABORT            0x04u
#define OD_SEC2_CLAIM_EXIT             0x05u
#define OD_SEC2_AUTH_HELLO             0x01u
#define OD_SEC2_AUTH_FINISH            0x02u
#define OD_SEC2_KEY_ROTATE             0x01u
#define OD_SEC2_KEY_ROTATE_CONFIRM     0x02u
#define OD_SEC2_KEY_UNCLAIM            0x03u

/* --------------------------------------------------------------------------
 * @opcode: 0x0070   @name: CMD_DIRECT_WRITE_START   @dir: host->device
 * @request:  UNCOMPRESSED: [0x00][0x70]  (no size, no data; all bytes via 0x71).
 *            COMPRESSED:   [0x00][0x70][uncompressed_size:4 LE][first zlib bytes...]
 *              -> remaining zlib bytes stream via CMD_DIRECT_WRITE_DATA (0x71).
 * @response: [0x00][0x70] (RESP_DIRECT_WRITE_START_ACK) on accept.
 * @errors:   [0xFF][0x70] (RESP_DIRECT_WRITE_ERROR path) on setup failure;
 *            [0xFF][0x70][err][0x00] with an UPLOAD-START error of SECTION
 *            4i, among them OD_ERR_STORE_FAILED (0x0A, @since 2.10) when a
 *            PRELOAD arm was invalidated or its slot cannot be opened
 *            (see 0x004A).
 * @state:    Begins a full-frame image session. Follow the START decision
 *            order in 0x004A, including replacement of an active transfer.
 * @limits:   START plaintext <= 200 bytes (encrypted: fit within 154 budget).
 * @targets:  Firmware | NRF54 | Silabs | NRF52811
 * -------------------------------------------------------------------------- */
#define CMD_DIRECT_WRITE_START         0x0070u

/* --------------------------------------------------------------------------
 * @opcode: 0x0071   @name: CMD_DIRECT_WRITE_DATA   @dir: host->device
 * @request:  [0x00][0x71][image_data...]  (chunk of the image / zlib stream)
 * @response: [0x00][0x71] (RESP_DIRECT_WRITE_DATA_ACK) per chunk.
 * @errors:   [0xFF][0x71] on write/decompress/overflow; for a partial (0x76)
 *            session the NACK data byte is an OD_ERR_PARTIAL_* code.
 * @state:    must follow a 0x70 or 0x76 START; also carries partial-stream data.
 * @limits:   <= 230 bytes (unencrypted) / <= 154 (encrypted).
 * @targets:  Firmware | NRF54 | Silabs | NRF52811
 * -------------------------------------------------------------------------- */
#define CMD_DIRECT_WRITE_DATA          0x0071u

/* --------------------------------------------------------------------------
 * @opcode: 0x0072   @name: CMD_DIRECT_WRITE_END   @dir: host->device
 * @request:  [0x00][0x72][refresh:1]  (+ optional [new_etag:4 BE]; presence by
 *            length). refresh: 0=FULL, 1=FAST/PARTIAL. The refresh byte is
 *            optional too: a bare [0x00][0x72] means refresh 0 (2.9).
 * @response: [0x00][0x72] (RESP_DIRECT_WRITE_END_ACK, data complete).
 *            For a panel write, completion notifications are:
 *              [0x00][0x73] RESP_DIRECT_WRITE_REFRESH_SUCCESS (refresh ran
 *                           and BUSY released), or
 *              [0x00][0x74] RESP_DIRECT_WRITE_REFRESH_TIMEOUT (timed out).
 *            With no panel attached BUSY reads idle, so the ACKs and 0x73
 *            arrive as for a real panel. This also applies to panel writes
 *            via 0x0076 partial, 0x0080 PIPE and 0x0085 drive write.
 *            For a stored upload, 0x73 / 0x74 report the store commit.
 *            See CMD_FLASH_PRELOAD (0x004A) for completion timeout.
 * @errors:   [0xFF][0x72] if incomplete (missing bytes / zlib flush) or if
 *            completion fails to start after the ACK.
 * @state:    Finalizes the 0x70 session and refreshes the panel or commits
 *            the slot, as selected by CMD_FLASH_PRELOAD.
 * @limits:   -
 * @targets:  Firmware | NRF54 | Silabs | NRF52811
 * -------------------------------------------------------------------------- */
#define CMD_DIRECT_WRITE_END           0x0072u

/* --------------------------------------------------------------------------
 * @opcode: 0x0073   @name: CMD_LED_ACTIVATE   @dir: host->device
 * @request:  [0x00][0x73][led_instance:1][flash_config:12]
 * @response: [0x00][0x73] (RESP_LED_ACTIVATE_ACK).
 * @errors:   [0xFF][0x73] on bad instance / config.
 * @state:    session required when security enabled.
 * @limits:   flash_config is a fixed 12-byte typed payload.
 * @targets:  Firmware | NRF54 | Silabs | NRF52811
 * @collision: [0x00][0x73] is also an upload completion notification.
 *            Distinguish these by command context. Do not send LED_ACTIVATE
 *            while waiting for an upload completion notification.
 * -------------------------------------------------------------------------- */
#define CMD_LED_ACTIVATE               0x0073u

/* --------------------------------------------------------------------------
 * @opcode: 0x0075   @name: CMD_LED_STOP   @dir: host->device
 * @request:  [0x00][0x75][led_instance:1]  (stop the LED pattern)
 * @response: [0x00][0x75] (RESP_LED_STOP_ACK).
 * @errors:   [0xFF][0x75] on bad instance.
 * @state:    session required when security enabled.
 * @limits:   -
 * @targets:  Firmware | NRF54 | Silabs      (NOT NRF52811)
 * -------------------------------------------------------------------------- */
#define CMD_LED_STOP                   0x0075u

/* --------------------------------------------------------------------------
 * @opcode: 0x0076   @name: CMD_PARTIAL_WRITE_START   @dir: host->device
 * @request:  [0x00][0x76][flags:1][old_etag:4 BE][new_etag:4 BE]
 *                       [x:2 BE][y:2 BE][width:2 BE][height:2 BE][initial stream...]
 *            17-byte fixed header, ALL BIG-ENDIAN (note: PIPE 0x80's partial
 *            extension packs the same geometry LITTLE-endian instead). Remaining
 *            stream bytes follow via 0x71 DATA; the transfer ends with 0x72.
 * @response: [0x00][0x76] on accept (then 0x71 ACKs, then 0x72 END + 0x73/0x74).
 * @errors:   [0xFF][0x76][OD_ERR_PARTIAL_*][0x00]  (namespace scoped to 0x76):
 *              0x01 OD_ERR_PARTIAL_ETAG_MISMATCH, 0x03 OD_ERR_PARTIAL_RECT_OOB,
 *              0x04 OD_ERR_PARTIAL_RECT_ALIGN,     0x05 OD_ERR_PARTIAL_FLAGS,
 *              0x06 OD_ERR_PARTIAL_STREAM,         0x07 OD_ERR_PARTIAL_UNSUPPORTED.
 *            (0x02 unused.) Any geometry/etag NACK clears the device's
 *            displayed_etag. See SECTION 4; do NOT emit OD_ERR_PIPE_START_* here.
 * @state:    requires 1bpp panel; x and width must be multiples of 8; old_etag
 *            must equal the currently displayed etag.
 * @limits:   START plaintext <= 200 bytes.
 * @targets:  Firmware | NRF54      (NOT Silabs, NOT NRF52811)
 * -------------------------------------------------------------------------- */
#define CMD_PARTIAL_WRITE_START        0x0076u

/* --------------------------------------------------------------------------
 * @opcode: 0x0077   @name: CMD_BUZZER   @dir: host->device
 * @request:  [0x00][0x77][buzzer_instance:1][outer_repeats:1][n_patterns:1][patterns...]
 * @response: [0x00][0x77] (RESP_BUZZER_ACK).
 * @errors:   [0xFF][0x77] on bad instance / config.
 * @state:    session required when security enabled.
 * @limits:   -
 * @targets:  Firmware | NRF54      (NOT Silabs, NOT NRF52811)
 * -------------------------------------------------------------------------- */
#define CMD_BUZZER                     0x0077u

/* --------------------------------------------------------------------------
 * @opcode: 0x0080   @name: CMD_PIPE_WRITE_START   @dir: host->device
 * @request:  10-byte header (22 when partial):
 *              [0x00][0x80][ver:1][flags:1][req_window:1][req_ack_every:1]
 *                          [client_max_frame:2 LE][total_size:4 LE]
 *              --- appended iff flags bit1 (PIPE_FLAG_PARTIAL) ---
 *                          [old_etag:4 LE][x:2 LE][y:2 LE][w:2 LE][h:2 LE]
 *              ver = PIPE_VERSION (1); flags bit0 = PIPE_FLAG_COMPRESSED (zlib),
 *              bit1 = PIPE_FLAG_PARTIAL. total_size = decompressed byte total
 *              (partial: plane_size * 2). All pipe fields are LITTLE-endian.
 * @response: [0x00][0x80][ver:1][max_window:1][max_ack_every:1]
 *                        [max_frame:2 LE][resp_flags:1]
 *              resp_flags bit0 = selective-repeat supported, bit1 = partial
 *              accepted. Device echoes its negotiated maxima (min-rule applies).
 * @errors:   [0xFF][0x80][OD_ERR_PIPE_START_*][0x00]  (namespace scoped to the
 *            0x80 START, DISTINCT from the 0x76 OD_ERR_PARTIAL_* set):
 *              0x01 OD_ERR_PIPE_START_BAD_HEADER   (bad length or version),
 *              0x02 OD_ERR_PIPE_START_UNKNOWN_FLAG,
 *              0x03 OD_ERR_PIPE_START_SIZE_MISMATCH,
 *              0x05 OD_ERR_PIPE_START_ETAG_MISMATCH        (partial),
 *              0x06 OD_ERR_PIPE_START_PARTIAL_UNSUPPORTED,
 *              0x07 OD_ERR_PIPE_START_RECT_INVALID          (partial).
 *            Also the UPLOAD-START errors of SECTION 4i in the same frame:
 *              0x08 OD_ERR_NEEDS_MIGRATION,
 *              0x0A OD_ERR_STORE_FAILED (full: a PRELOAD arm was
 *                   invalidated or its slot cannot be opened; see 0x004A.
 *                   @since 2.10).
 *            (0x04 unused.) See SECTION 4; do NOT emit OD_ERR_PARTIAL_* here --
 *            0x03/0x05/0x06/0x07 mean different things in the two namespaces.
 * @state:    For full-frame START, follow the 0x004A decision order.
 *            After dispatcher and session gates, a PIPE START refused
 *            for its origin leaves any in-flight transfer alone. Every
 *            other PIPE START aborts it, including one with an unknown
 *            version or too short for its flags byte.
 *            A new session starts with seq = 0.
 * @limits:   window/ack_every 1..32; frame <= PIPE_MAX_FRAME (244).
 * @targets:  Firmware      (NOT NRF54, NOT Silabs, NOT NRF52811)
 * -------------------------------------------------------------------------- */
#define CMD_PIPE_WRITE_START           0x0080u

/* --------------------------------------------------------------------------
 * @opcode: 0x0081   @name: CMD_PIPE_WRITE_DATA   @dir: host->device (and the
 *          device->host ACK/NACK opcode)
 * @request:  [0x00][0x81][seq:1][data...]
 *              seq = chunk index mod 256 (reset to 0 by each 0x80 START).
 *              When encrypted, [seq][data] is the inner plaintext payload.
 * @response: SACK ACK (7 bytes): [0x00][0x81][highest_seen:1][ack_mask:4 LE]
 *              mask bit i (LSB first) = chunk (highest_seen-1-i) received;
 *              highest_seen is implicitly acked. ACK cadence = negotiated N.
 *            NACK (8 bytes, FATAL): [0xFF][0x81][err:1][highest_seen:1][ack_mask:4 LE]
 *              err: 0x02 decompress error, 0x03 write/size error, 0x04 protocol.
 * @errors:   see NACK above; after a NACK, further 0x81 frames are discarded
 *            until the next 0x80 START or disconnect.
 * @state:    out-of-order frames buffered in a 33-slot reorder queue; window W.
 * @limits:   data <= frame_eff - PIPE_FRAME_OVERHEAD (3); frame_eff <= 244.
 * @targets:  Firmware      (NOT NRF54, NOT Silabs, NOT NRF52811)
 * -------------------------------------------------------------------------- */
#define CMD_PIPE_WRITE_DATA            0x0081u

/* --------------------------------------------------------------------------
 * @opcode: 0x0082   @name: CMD_PIPE_WRITE_END   @dir: host->device
 * @request:  [0x00][0x82][refresh:1]  (+ optional [new_etag:4 BE]; presence by
 *            length). Full-frame: refresh 0=FULL,1=FAST. Partial-negotiated:
 *            0=FULL,1=FAST,2/absent=PARTIAL.
 * @response: a tail-flush SACK [0x00][0x81]... first, then
 *              [0x00][0x82] end-ACK, then a completion notification
 *              if completion starts:
 *              [0x00][0x73] panel refresh success or slot commit success,
 *              [0x00][0x74] panel refresh timeout or slot commit failure.
 *            The full START's PRELOAD disposition determines whether the
 *            notification describes the panel or the store.
 * @errors:   [0xFF][0x82] if incomplete (a hole remains / byte count short)
 *            or if completion fails to start after the ACK.
 * @state:    client must not send END until every chunk is acked.
 * @limits:   -
 * @targets:  Firmware      (NOT NRF54, NOT Silabs, NOT NRF52811)
 * @collision: 0x0082 is PIPE_WRITE_END here. NFC moved OFF 0x0082 to 0x0083 in
 *            protocol v2 precisely to end the historical opcode clash.
 * -------------------------------------------------------------------------- */
#define CMD_PIPE_WRITE_END             0x0082u

/* --------------------------------------------------------------------------
 * @opcode: 0x0083   @name: CMD_NFC_ENDPOINT   @dir: host->device
 * @request:  [0x00][0x83][sub:1][sub-specific payload...]  where sub =
 *              NFC_SUB_READ        0x00 : (no more payload) read the tag.
 *              NFC_SUB_WRITE       0x01 : [rec_type:1][len:2 BE][payload:len]
 *                                          single-shot write (<= ~120 B app data).
 *              NFC_SUB_WRITE_START 0x10 : [rec_type:1][total_len:2 BE]
 *                                          begin a chunked write (buffer <= 512 B).
 *              NFC_SUB_WRITE_DATA  0x11 : [chunk...]  (append; needs active START)
 *              NFC_SUB_WRITE_END   0x12 : (no payload) commit; received==total.
 *            rec_type is one of OD_NFC_REC_* (below).
 * @response: NOTE the 3rd byte is an NFC SUB-STATUS, a DIFFERENT field from the
 *            opcode echo -- it happens to reuse values 0x80/0x81/0x82:
 *              READ ok : [0x00][0x83][NFC_STATUS_READ_DATA 0x80][rec_type:1][len:2 BE][data:len]
 *              WRITE ok (single / chunk END): [0x00][0x83][NFC_STATUS_WRITE_COMMITTED 0x81]
 *              WRITE_START / WRITE_DATA ok  : [0x00][0x83][NFC_STATUS_CHUNK_ACCEPTED 0x82]
 * @errors:   [0xFF][0x83][0xFF][NFC_ERR_*] (4-byte NACK; 4th byte is the code):
 *              0x01 malformed/short, 0x02 read failed, 0x03 tag write failed,
 *              0x04 unknown sub-command, 0x05 invalid rec_type,
 *              0x06 bad total_len (0 or >512), 0x07 chunk without active START
 *              (or wrong connection), 0x08 chunk overflow past total_len,
 *              0x09 END with received != total_len.
 * @state:    chunked write is per-connection: START binds the connection; DATA
 *            from another connection -> 0x07. Buffer size 512 bytes.
 * @limits:   single-write app data threshold ~120 B; chunk buffer 512 B.
 * @targets:  NRF54 | Silabs      (NOT Firmware, NOT NRF52811)
 * @since:    v2
 * @changed:  moved 0x0082 -> 0x0083 in protocol v2 to resolve the collision
 *            with CMD_PIPE_WRITE_END. Old 0x0082 NFC frames are now rejected
 *            (clean cutover, no alias). The NFC sub-status value 0x82
 *            ("chunk accepted") is UNRELATED to the retired 0x0082 opcode --
 *            do not confuse the two.
 * -------------------------------------------------------------------------- */
#define CMD_NFC_ENDPOINT               0x0083u

/* --------------------------------------------------------------------------
 * @opcode: 0x0084   @name: CMD_SPI_RAW   @dir: host->device
 * @purpose:  Debug/bring-up escape hatch: drive the panel's SPI bus directly
 *            so register sequences, init sequences and custom waveforms can be
 *            tried without a firmware rebuild.
 * @request:  [0x00][0x84][sub:1][args...]
 *              sub = 0x00 OPEN   [flags:1] (optional; absent = 0)
 *                      flags bit0 = run the bound set's panel init up to the
 *                                   image marker. With bit0 clear, OPEN brings
 *                                   up the rail and configures SPI/GPIO.
 *                                   On a build with panel candidates, OPEN
 *                                   may also send a binding probe, even with
 *                                   bit0 clear (0xB4, opendisplay_structs.h).
 *                    0x01 CMD    [cmd:1][data...]
 *                      cmd byte is clocked with D/C low, any trailing bytes
 *                      with D/C high (the usual command-then-parameters shape).
 *                    0x02 DATA   [data...]
 *                      all bytes with D/C high. Use to continue a payload that
 *                      does not fit in one frame (see @limits).
 *                    0x06 DATA_NOACK [data...]
 *                      identical to DATA but emits NO response, so the host
 *                      can stream with write-without-response. Intended for
 *                      bulk pixel/LUT payloads where a round trip per frame
 *                      dominates. No error can be reported; follow the burst
 *                      with an ACKed sub-opcode to resynchronise.
 *                    0x03 BUSY   [timeout_ms:2 LE]
 *                    0x04 RESET  [hold_ms:1]
 *                      drives RST low for hold_ms (clamped 1..50), then high.
 *                    0x05 CLOSE
 *                      sleep + power the rail down. Idempotent.
 * @response: [0x00][0x84][sub:1][...]
 *              OPEN/CMD/DATA/RESET/CLOSE: no extra data.
 *              BUSY: [elapsed_ms:2 LE][busy:1]  busy = 1 if STILL busy at
 *                    timeout (i.e. it timed out), 0 if BUSY released in time.
 * @errors:   [0xFF][0x84][err:1][sub:1], err = OD_ERR_SPI_RAW_* (SECTION 4f).
 * @state:    OPEN starts a session that PERSISTS across commands -- this is
 *            the whole point. A raw command that re-initialises between calls
 *            is useless for register debugging, because the reset silently
 *            discards whatever the previous call staged.
 *            OPEN first aborts any in-flight direct-write transfer (they share
 *            one panel object). A BLE disconnect force-closes the session, so
 *            a dropped link cannot leave the rail powered or the panel driving.
 * @limits:   one frame carries <= 244 bytes total, so a single CMD moves ~240
 *            data bytes; chain 0x02 DATA for more. BUSY timeout <= 90000 ms.
 * @security: no special case -- it sits in the normal dispatch switch and so
 *            inherits the standard gate: when encryption is enabled an
 *            unauthenticated caller gets RESP_AUTH_REQUIRED and never reaches
 *            the handler.
 * @caution:  this bypasses every driver-level safety check. A malformed
 *            sequence can leave the panel powered, mid-refresh, or driven with
 *            a DC-imbalanced waveform, which degrades e-paper over time.
 *            Prefer an explicit CLOSE rather than relying on disconnect.
 * @targets:  Unified (esp32-idf, nordic-zephyr, efr32bg22-slc) | Silabs
 * @since:    2.3 (shipped first in the Firmware_Silabs vendored copy; folded
 *            back here for parity)
 * -------------------------------------------------------------------------- */
#define CMD_SPI_RAW                    0x0084u

/* CMD_SPI_RAW sub-opcodes (request byte 2). */
#define SPI_RAW_SUB_OPEN               0x00u
#define SPI_RAW_SUB_CMD                0x01u
#define SPI_RAW_SUB_DATA               0x02u
#define SPI_RAW_SUB_BUSY               0x03u
#define SPI_RAW_SUB_RESET              0x04u
#define SPI_RAW_SUB_CLOSE              0x05u
/* 0x06 DATA_NOACK: same as DATA but sends NO response, so the host can stream
 * with BLE write-without-response instead of paying a round trip per frame.
 * This is how CMD_DIRECT_WRITE_DATA (0x71) already moves bulk pixels; the
 * ACK-per-frame cost dominated an early 16-colour render (54 s for 327 frames,
 * i.e. ~165 ms each, almost all of it latency rather than transfer).
 * Errors cannot be reported, by construction. Follow a burst with any ACKed
 * sub-opcode (e.g. BUSY) to resynchronise and confirm the session is alive. */
#define SPI_RAW_SUB_DATA_NOACK         0x06u

/* CMD_SPI_RAW OPEN flags (request byte 3). */
#define SPI_RAW_OPEN_FLAG_PANEL_INIT   0x01u   /* also run the full panel init */

/* --------------------------------------------------------------------------
 * @opcode: 0x0085   @name: CMD_DRIVE_WRITE_START   @dir: host->device
 * @request:  [0x00][0x85][mode:1][refresh:1][flags:1][rsv:2]
 *              [old_etag:4 BE]            present IFF flags bit3 ETAG (2.5)
 *              [x:2][y:2][w:2][h:2] LE    present IFF flags bit4 RECT (2.6)
 *              [uncompressed_size:4 LE]   present IFF flags bit0 COMPRESSED
 *              [first data bytes...]
 * @response: [0x00][0x85][mode:1][passes:1][temp_c:1] on accept.
 *              `mode`   = the mode ACTUALLY SELECTED. The device enforces the
 *                         mode's temp_policy (display_mode packet,
 *                         opendisplay_structs.h): under policy SUBSTITUTE it
 *                         may answer with a different, temperature-legal mode
 *                         than the one requested. A host MUST read this back
 *                         rather than assume its request was honoured.
 *              `passes` = how many frames the device now expects, read from
 *                         the CONFIG rather than assumed, so a host need not
 *                         duplicate the mode table.
 *              `temp_c` = device's best panel-temperature estimate, int8
 *                         two's complement in degrees C; 0x7F = unknown.
 * @errors:   [0xFF][0x85][err:1][mode:1], err = OD_ERR_DRIVE_* (SECTION 4e).
 *
 * @doc: A full-frame write that names the config-declared DRIVE MODE up front.
 *
 *       WHY NOT JUST REUSE 0x0070. The mode has to be known at START: this
 *       driver uploads the waveform as part of the init sequence, BEFORE the
 *       frame. The selected drive mode names the waveform. The START
 *       `refresh` byte is ignored; send 0.
 *
 *       MULTI-PASS IS ONE TRANSFER, NOT THREE. A 3-pass mode drives the panel
 *       three times with different pixel data; the host declares
 *       passes * frame_bytes and streams the frames back to back, and the
 *       device advances to the next pass at each frame boundary. One session
 *       means one zlib stream across all three frames -- which matters, because
 *       consecutive passes of the same image are highly correlated -- and it
 *       keeps the panel rail up across the sequence without a keep-power flag.
 *       The device never has to guess how many frames are still coming: it
 *       knows the pass count from config and the host declared the total.
 *
 *       The host does NOT need to hardcode pass counts. It reads the
 *       display_mode packet out of the config, or takes `passes` from this
 *       command's ACK.
 *
 * @flags: bit0 COMPRESSED  payload carries uncompressed_size + zlib stream
 *         bit1 PIPELINED   refused UNSUPPORTED on Unified, even on a build
 *                          that implements 0x0080. Leave clear.
 *         bit2 INLINE_LUT  the stream starts with rsv (LE) bytes of raw tables
 *                          that stand in for the stored 0xAF slots (targets
 *                          with a waveform cache; others refuse UNSUPPORTED).
 *         bit3 ETAG        old_etag follows the header (2.5). Non-zero and not
 *                          the displayed etag -> 0x09 ETAG_MISMATCH, refused
 *                          before binding drive data or sending panel commands
 *                          for the write. 0 = the host claims nothing.
 *                          Any accepted 0x0085 clears the displayed etag; set
 *                          a new one with 0x0072 END's new_etag. Send only to
 *                          proto_minor >= 5: older firmware ignores flags it
 *                          does not know and would read old_etag as data.
 *                          THE ASK (2.6): a built-in controller (0xB3) whose
 *                          mode is FAST (display_mode tail) draws against its
 *                          own record of the glass. When that record is lost
 *                          and the claim MATCHES, the write is refused 0x09
 *                          with the displayed etag KEPT and nothing drawn. The
 *                          host then sends the frame the glass shows in the
 *                          mode whose lut_slot[0] is LOAD_STATE (0xFE),
 *                          claiming that etag and naming it again as END's
 *                          new_etag, and retries the original write. A stale
 *                          prior is refused on the load-state write itself, so
 *                          a wrong record is never loaded. Unclaimed whole
 *                          frames in a FAST mode are drawn with the
 *                          controller's full refresh instead of asking.
 *         bit4 RECT        [x,y,w,h] u16 LE follow old_etag (2.6): the mode is
 *                          drawn on that rectangle; the rest of the glass is
 *                          left as it is. The stream is a w x h frame at the
 *                          mode's colour_scheme (packed as a whole frame of
 *                          that size), size = passes * bytes(w,h); a FAST
 *                          SEQUENCE mode must have one pass and streams the
 *                          rectangle's old plane then its new plane (x2).
 *                          A built-in controller FAST mode streams the new
 *                          plane only and uses its own record (THE ASK above).
 *                          Every pass uses the same rectangle.
 *                          Rules, checked at START before any step of the
 *                          requested pass is sent. Binding may probe first:
 *                            - requires bit3 ETAG with a non-zero claim:
 *                              BAD_ARGS without one, ETAG_MISMATCH if it does
 *                              not match. END's new_etag names the composite,
 *                              which only the host holding the prior can name.
 *                            - the mode's tail must set AREA or FAST
 *                              (opendisplay_structs.h, display_mode tail);
 *                              neither, a non-linear frame layout, a load-state
 *                              mode or PIPELINED -> UNSUPPORTED.
 *                            - w, h > 0, x+w <= width, y+h <= height, x and w
 *                              multiples of the mode's rect_align (0 = 8),
 *                              itself a multiple of the scheme's pixels per
 *                              byte -> else BAD_ARGS.
 *                            - never substituted: temp_policy SUBSTITUTE
 *                              refuses TEMP_RANGE, and a built-in controller
 *                              asks rather than falling back to a full refresh.
 *                            - a target that cannot draw a window (no
 *                              WINDOW escape, no built-in controller) refuses
 *                              UNSUPPORTED.
 *                          Firmware from 2.5 refuses bit4 BAD_ARGS as
 *                          reserved, so trying it is safe on any device that
 *                          takes ETAG.
 *         bits5-7 reserved, must be 0; refused BAD_ARGS from 2.5 on, so a
 *                          later flag cannot be misread by this firmware.
 * @rsv:   2 bytes, must be 0 unless INLINE_LUT. (Per-upload temperature was a candidate here;
 *         resolved instead by device-side temp_policy enforcement + the ACK's
 *         temp_c -- see @response.)
 * @state: a START that takes ownership aborts any in-flight transfer.
 *         Data flows via 0x0071, and the session finalises with 0x0072.
 *         A sequence containing an escape this target does not implement is
 *         refused AT START with 0x07 SEQ_UNSUPPORTED, without sending any
 *         step of the refused sequence. Panel power-up, a separate binding
 *         probe and the bound set's sleep sequence may still perform I/O
 *         (see the drive-sequence escape table in opendisplay_structs.h).
 * @timing: a pass boundary is a panel REFRESH and can land on ANY data chunk;
 *         hosts must size per-chunk ack timeouts for the slowest declared
 *         mode, not for link latency (observed refreshes: ~2.5 s to 35 s).
 * @targets:  Unified (esp32-idf, nordic-zephyr, efr32bg22-slc) | Silabs
 * @since:    2.3 (DRIVER_MIGRATION.md Rev 2)
 * -------------------------------------------------------------------------- */
#define CMD_DRIVE_WRITE_START          0x0085u

/* CMD_DRIVE_WRITE_START flags (request byte 4). */
#define DRIVE_WRITE_FLAG_COMPRESSED    0x01u
#define DRIVE_WRITE_FLAG_PIPELINED     0x02u   /* refused on Unified */
#define DRIVE_WRITE_FLAG_ETAG          0x08u   /* old_etag:4 BE after the header (2.5) */
#define DRIVE_WRITE_FLAG_RECT          0x10u   /* x,y,w,h:2 LE each after old_etag (2.6) */
#define DRIVE_WRITE_FLAG_RESERVED      0xE0u   /* bits 5-7: refused BAD_ARGS (2.5) */

/* ==========================================================================
 * SECTION 2 -- RESPONSE / STATUS BYTES (8-bit)
 * ==========================================================================
 * A response frame is [status][cmd_echo][data]. cmd_echo is the low byte of
 * the command, as are the RESP_* echo constants below. SEC2 auth refusals
 * carry RESP_AUTH_REQUIRED in data[0] (SECTION 10).
 * ========================================================================== */

/* Shared response values. SEC2 uses RESP_AUTH_REQUIRED at frame position 2. */
#define RESP_ACK                       0x00u   /* success */
#define RESP_NACK                      0xFFu   /* failure; data[0] often an error code */
#define RESP_AUTH_REQUIRED             0xFEu   /* gated command sent without a live session */

/* Command-echo bytes (frame position 1) = low byte of the matching CMD_*. */
#define RESP_CONFIG_READ               0x40u
#define RESP_CONFIG_WRITE              0x41u
#define RESP_CONFIG_CHUNK              0x42u
#define RESP_FIRMWARE_VERSION          0x43u
#define RESP_MSD_READ                  0x44u
#define RESP_CONFIG_CLEAR              0x45u
#define RESP_READ_IDENT                0x46u
#define RESP_FLASH_INFO                0x47u
#define RESP_FLASH_LIST                0x48u
#define RESP_FLASH_ERASE               0x49u
#define RESP_FLASH_PRELOAD             0x4Au
#define RESP_FLASH_DISPLAY             0x4Bu
#define RESP_ACTION_INFO               0x4Cu
#define RESP_ACTION_FIRE               0x4Du
#define RESP_AUTHENTICATE              0x50u
#define RESP_ENTER_DFU                 0x51u
#define RESP_POWER_OFF                 0x52u
#define RESP_DEEP_SLEEP                0x53u

/* Direct-write family (Firmware / NRF52811 + shared). The completion
 * notifications also apply to PIPE. Interpret them by the START disposition
 * (panel or PRELOAD-armed slot), see CMD_FLASH_PRELOAD. */
#define RESP_DIRECT_WRITE_START_ACK        0x70u
#define RESP_DIRECT_WRITE_DATA_ACK         0x71u
#define RESP_DIRECT_WRITE_END_ACK          0x72u
/* Panel refresh or slot commit succeeded. */
#define RESP_DIRECT_WRITE_REFRESH_SUCCESS  0x73u
/* Panel refresh timed out or slot commit failed. */
#define RESP_DIRECT_WRITE_REFRESH_TIMEOUT  0x74u
#define RESP_DIRECT_WRITE_ERROR            0xFFu   /* direct-write NACK status (== RESP_NACK) */

/* LED / buzzer acks. */
#define RESP_LED_ACTIVATE_ACK          0x73u
#define RESP_LED_STOP_ACK              0x75u
#define RESP_BUZZER_ACK                0x77u

/* NFC endpoint echo byte (was 0x82u in protocol v1; see CMD_NFC_ENDPOINT). */
#define RESP_NFC_ENDPOINT              0x83u

/* Raw-SPI / config-driven drive echo bytes. */
#define RESP_SPI_RAW                   0x84u
#define RESP_DRIVE_WRITE_START         0x85u

/* @collision: [0x00][0x73] is either a CMD_LED_ACTIVATE ACK or an upload
 *   completion notification after END (0x0072/0x0082). In the latter case,
 *   START determines whether it reports panel refresh or slot commit
 *   success (0x004A). Distinguish by command context. Do not send
 *   LED_ACTIVATE while waiting for upload completion. */

/* ==========================================================================
 * SECTION 3 -- AUTHENTICATE STATUS (3rd byte of a 0x50 response)
 * ========================================================================== */
#define AUTH_STATUS_CHALLENGE          0x00u
#define AUTH_STATUS_SUCCESS            AUTH_STATUS_CHALLENGE  /* alias: step-2 success == challenge value */
#define AUTH_STATUS_FAILED             0x01u   /* wrong key */
#define AUTH_STATUS_ALREADY            0x02u   /* already authenticated */
#define AUTH_STATUS_NOT_CONFIG         0x03u   /* encryption not configured */
#define AUTH_STATUS_RATE_LIMIT         0x04u   /* >=10 attempts / 60 s */
#define AUTH_STATUS_V2_REQUIRED        0x05u   /* firmware 3.x: claimed device, use SEC_AUTH 0x0056 (@since 2.8) */
#define AUTH_STATUS_ERROR              0xFFu   /* generic error */

/* ==========================================================================
 * SECTION 4 -- OPCODE-SCOPED NACK ERROR NAMESPACES
 * ==========================================================================
 * NACK error bytes are opcode-SCOPED, never global: data[0] of a NACK is only
 * meaningful once you know the echoed opcode (byte 1). This section holds the
 * distinct, PREFIXED error namespaces -- one per handler -- so a byte value can
 * be reused with different meanings and stay unambiguous on the wire. The NFC
 * namespace lives in SECTION 5 (NFC_ERR_*, the 4th byte of
 * [0xFF][0x83][0xFF][err]); it is cross-referenced but NOT redefined here.
 *
 * SCOPING RULE
 *   The 0x76 (OD_ERR_PARTIAL_*) and 0x80-START (OD_ERR_PIPE_START_*) sets below
 *   DELIBERATELY REUSE byte values 0x03, 0x05, 0x06 and 0x07 with DIFFERENT
 *   meanings. They must NEVER be cross-applied: the echoed opcode is the only
 *   thing that disambiguates them. E.g. byte 0x03 == OD_ERR_PARTIAL_RECT_OOB
 *   under a 0x76 NACK but OD_ERR_PIPE_START_SIZE_MISMATCH under a 0x80 NACK.
 *
 * IMPLEMENTATION GUIDANCE (for firmware handlers adopting these constants)
 *   - CMD_PARTIAL_WRITE_START (0x76) MUST use only OD_ERR_PARTIAL_* or 4i
 *     codes 0x08 / 0x09. Its DATA and END use OD_ERR_PARTIAL_* only.
 *   - CMD_PIPE_WRITE_START (0x80) MUST use only OD_ERR_PIPE_START_* or
 *     the 4i codes allowed for its mode. Only full PIPE START may emit
 *     0x0A.
 *   - The NFC handler (CMD_NFC_ENDPOINT 0x83) MUST emit ONLY NFC_ERR_* codes
 *     (SECTION 5).
 *   - The CMD_POWER_OFF handler (0x52) MUST emit ONLY OD_ERR_POWER_OFF_*
 *     codes (SECTION 4d); the CMD_DEEP_SLEEP handler (0x53) ONLY
 *     OD_ERR_DEEP_SLEEP_* codes (SECTION 4c).
 *   Each handler MUST use only its own namespace and the UPLOAD-START
 *   errors that 4i permits for its opcode and mode. Code 0x0A is only for
 *   full-frame 0x0070 and full PIPE 0x0080 STARTs. The echoed opcode scopes
 *   overlapping values.
 * --------------------------------------------------------------------------
 * 4a. PARTIAL-WRITE errors -- scope: CMD_PARTIAL_WRITE_START (0x76) and its
 *     0x71 DATA / 0x72 END frames.  NACK frame: [0xFF][0x76][err][0x00].
 *     (0x02 is intentionally unused in this set.)
 * -------------------------------------------------------------------------- */
#define OD_ERR_PARTIAL_ETAG_MISMATCH   0x01u   /* old_etag != displayed etag */
#define OD_ERR_PARTIAL_RECT_OOB        0x03u   /* rectangle out of panel bounds */
#define OD_ERR_PARTIAL_RECT_ALIGN      0x04u   /* x / width not a multiple of 8 */
#define OD_ERR_PARTIAL_FLAGS           0x05u   /* bad / unsupported flags */
#define OD_ERR_PARTIAL_STREAM          0x06u   /* stream / length error */
#define OD_ERR_PARTIAL_UNSUPPORTED     0x07u   /* partial write unsupported (e.g. not 1bpp) */

/* --------------------------------------------------------------------------
 * 4b. PIPE-START errors -- scope: CMD_PIPE_WRITE_START (0x80) ONLY.
 *     NACK frame: [0xFF][0x80][err][0x00].  DISTINCT namespace from 4a: the
 *     shared byte values (0x03/0x05/0x06/0x07) mean different things here.
 *     (0x04 is unused in this set.)  Note: the in-flight 0x81 PIPE_WRITE_DATA
 *     NACK carries its OWN handler-local err byte (see CMD_PIPE_WRITE_DATA
 *     @response) and is not part of this START namespace.
 * -------------------------------------------------------------------------- */
#define OD_ERR_PIPE_START_BAD_HEADER          0x01u   /* bad length or version */
#define OD_ERR_PIPE_START_UNKNOWN_FLAG        0x02u   /* unknown flags bit set */
#define OD_ERR_PIPE_START_SIZE_MISMATCH       0x03u   /* total_size inconsistent */
#define OD_ERR_PIPE_START_ETAG_MISMATCH       0x05u   /* partial: old_etag mismatch */
#define OD_ERR_PIPE_START_PARTIAL_UNSUPPORTED 0x06u   /* partial mode not supported */
#define OD_ERR_PIPE_START_RECT_INVALID        0x07u   /* partial: invalid rectangle */

/* --------------------------------------------------------------------------
 * 4c. DEEP-SLEEP errors -- scope: CMD_DEEP_SLEEP (0x0053) ONLY.
 *     NACK frame: [0xFF][0x53][err][0x00].  Byte values 0x00..0x04 are reused
 *     from other namespaces -- scoped by the echoed opcode, as always. Note
 *     0x00 IS a valid error code here (a NACK's data[0], never a success
 *     marker). CLIENT RULE: 0x01-0x04 mean "rejected, device still AWAKE and
 *     reachable"; ONLY 0x00 means deep sleep is unsupported on the target.
 *     Never conflate the two classes.
 * -------------------------------------------------------------------------- */
#define OD_ERR_DEEP_SLEEP_UNSUPPORTED  0x00u   /* target has no deep sleep (nRF) */
#define OD_ERR_DEEP_SLEEP_DISABLED     0x01u   /* deep_sleep_time_seconds == 0 in config */
#define OD_ERR_DEEP_SLEEP_NOT_BATTERY  0x02u   /* power_mode != 1 (mains-powered) */
#define OD_ERR_DEEP_SLEEP_BAD_ARGS     0x03u   /* extended form: range, reserved flag, PERSIST > 65535 */
#define OD_ERR_DEEP_SLEEP_PERSIST_FAILED 0x04u /* extended form: stored-config write failed */

/* --------------------------------------------------------------------------
 * 4d. POWER-OFF errors -- scope: CMD_POWER_OFF (0x0052) ONLY.
 *     NACK frame: [0xFF][0x52][err][0x00].
 * -------------------------------------------------------------------------- */
#define OD_ERR_POWER_OFF_UNSUPPORTED   0x00u   /* no D-FF power latch on this target */

/* --------------------------------------------------------------------------
 * 4e. DRIVE-WRITE errors -- scope: CMD_DRIVE_WRITE_START (0x0085) ONLY.
 *     NACK frame: [0xFF][0x85][err][mode].  Byte values overlap 4a/4b as
 *     usual -- scoped by the echoed opcode.
 * -------------------------------------------------------------------------- */
#define OD_ERR_DRIVE_BAD_ARGS          0x01u   /* short payload / reserved != 0 */
#define OD_ERR_DRIVE_NO_CONFIG         0x02u   /* no display, or no drive data */
#define OD_ERR_DRIVE_BAD_MODE          0x03u   /* mode_index not in config */
#define OD_ERR_DRIVE_BAD_SIZE          0x04u   /* declared size != passes*frame */
#define OD_ERR_DRIVE_UNSUPPORTED       0x05u   /* e.g. PIPELINED on this target */
#define OD_ERR_DRIVE_TEMP_RANGE        0x06u   /* temp outside mode range, temp_policy = REJECT */
/* START refused for an unsupported sequence escape before sending any
 * step of the sequence. A binding probe may have run. */
#define OD_ERR_DRIVE_SEQ_UNSUPPORTED   0x07u
#define OD_ERR_DRIVE_PANEL_BUSY        0x08u   /* the panel stayed BUSY while pass 0 was
                                                * brought up; transient, retry */
#define OD_ERR_DRIVE_ETAG_MISMATCH     0x09u   /* flags ETAG: old_etag != the displayed
                                                * etag; the panel was not touched and the
                                                * displayed etag is now 0 -- send a full
                                                * frame (2.5). On a MATCHING claim: a
                                                * built-in controller lost its record of
                                                * the glass and asks for it, etag kept --
                                                * see 0x0085 THE ASK (2.6) */

/* --------------------------------------------------------------------------
 * 4i. UPLOAD-START errors -- scope: the START of CMD_DIRECT_WRITE_START
 *     (0x0070), CMD_PARTIAL_WRITE (0x0076) and PIPE (0x0080). The byte goes
 *     where each START's NACK puts its error: [0xFF][0x70][err][0x00],
 *     [0xFF][0x76][err][0x00] (4a namespace), [0xFF][0x80][err][0x00]
 *     (4b). Codes 0x08 and 0x09 belong to this START namespace. Code 0x0A
 *     applies only to 0x0070 and full PIPE 0x0080 STARTs at step 5 of the
 *     0x004A decision order. Partial writes (0x0076 or partial PIPE 0x0080)
 *     and drive writes (0x0085) never emit 0x0A.
 * -------------------------------------------------------------------------- */
#define OD_ERR_NEEDS_MIGRATION         0x08u   /* config has no drive packets for the
                                                * display (or mode 0 breaks the mode-0
                                                * rule): write a config with drive data */
#define OD_ERR_PANEL_BUSY              0x09u   /* the panel stayed BUSY while the upload
                                                * brought it up; transient, retry. Not
                                                * sent by PIPE, which ACKs before the
                                                * panel comes up */
/* Step 5 of the full-frame START order (0x004A) found an invalidated arm
 * or could not open the armed slot. The host stops.
 * @since 2.10 */
#define OD_ERR_STORE_FAILED            0x0Au

/* --------------------------------------------------------------------------
 * 4g. CONFIG-WRITE errors and commit rules -- scope: CMD_CONFIG_WRITE
 *     (0x0041), CMD_CONFIG_CHUNK (0x0042) and CMD_CONFIG_CLEAR (0x0045).
 *     NACK frame: [0xFF][0x41|0x42|0x45][err][0x00] where specified.
 *     BUSY is checked at commit (single 0x0041, final 0x0042 or 0x0045).
 *     Refuse with OD_ERR_CONFIG_WRITE_BUSY while a Direct, partial, PIPE
 *     or drive transfer or a store transaction (including ERASE) is in
 *     progress, while a display is queued or a refresh runs, or while a
 *     display pass reads the stored config.
 *     A boot screen that has not started is not a queued display: it
 *     reads the config when it draws. A device may still answer BUSY for
 *     it, but only if the boot screen can draw while the connection
 *     stays open.
 *     A host upload's refresh or store transaction ends no later than
 *     its 0x73 / 0x74.
 *     Staging chunks are exempt from BUSY. A refused write changes no
 *     committed state or pending arms. A refused commit ends a chunked
 *     write; the host retries from 0x0041. A config commit remounts the
 *     raw store.
 *     Only a committed 0x0041, final 0x0042 or successful 0x0045
 *     invalidates all pending PRELOAD arms. This holds across BLE and
 *     LAN connections at commit, regardless of reply delivery.
 *     Serialize the BUSY check and commit against START (0x004A), store
 *     transactions and display work. The BUSY rule prevents a commit
 *     during an armed START's transfer or store transaction, so no
 *     further overlap rules apply.
 *     Factory config import runs at boot, before mounting the store or
 *     establishing any connection, so there are no arms to invalidate.
 *     CMD_DEEP_SLEEP PERSIST does not count as a config write here.
 * -------------------------------------------------------------------------- */
#define OD_ERR_CONFIG_WRITE_FAILED     0x00u   /* malformed, oversize or storage error */
/* Commit blocked by transfer, store transaction or display work (4g). */
#define OD_ERR_CONFIG_WRITE_BUSY       0x01u
#define OD_ERR_CONFIG_READ_ONLY        0x02u   /* the config cannot be written: firmware_flags
                                                * CONFIG_READ_ONLY (third-party firmware, or
                                                * a locked OpenDisplay config). Do not retry
                                                * (@since 2.9) */
#define OD_ERR_CONFIG_SECRET_NEEDS_CLAIM 0x10u /* 3.x: the config carries secrets (WiFi
                                                * password, keys) and the device is not
                                                * claimed (@since 2.8) */
#define OD_ERR_CONFIG_KEY_MISMATCH     0x11u   /* 3.x: 0x27 names a key other than the
                                                * device key (@since 2.8) */

/* --------------------------------------------------------------------------
 * 4h. SEC2 errors -- scope: CMD_SEC_STATUS..CMD_SEC_KEY (0x0054-0x0057), one
 *     namespace for all four.  NACK frame: [0xFF][cmd_lo][sub][err], always
 *     plaintext for 0x0054-0x0056, sealed for 0x0057.  sub = the request's
 *     sub byte, 0x00 when it was too short to carry one.
 * -------------------------------------------------------------------------- */
#define OD_SEC_ERR_MALFORMED           0x01u   /* length, fragment, version or sub */
#define OD_SEC_ERR_BAD_STATE           0x02u   /* message out of order: restart */
#define OD_SEC_ERR_RATE_LIMITED        0x03u   /* too many handshake starts: wait 60 s */
#define OD_SEC_ERR_NOT_IN_CLAIM_MODE   0x04u   /* unclaimed, normal mode: ask for the gesture */
#define OD_SEC_ERR_ALREADY_CLAIMED     0x05u   /* has a key: use SEC_AUTH */
#define OD_SEC_ERR_NOT_CLAIMED         0x06u   /* SEC_AUTH / SEC_KEY without a key */
#define OD_SEC_ERR_AUTH_FAILED         0x07u   /* proof or confirmation tag mismatch */
#define OD_SEC_ERR_EXPIRED             0x08u   /* step after its timeout: restart */
#define OD_SEC_ERR_BAD_POINT           0x09u   /* peer public key failed validation */
#define OD_SEC_ERR_CRYPTO_ERROR        0x0Au   /* device engine failure (RNG, ECC) */
#define OD_SEC_ERR_STORAGE_ERROR       0x0Bu   /* persisting failed, previous state kept */
#define OD_SEC_ERR_BUSY                0x0Cu   /* another long operation: retry */
#define OD_SEC_ERR_ATTEMPTS_EXHAUSTED  0x0Du   /* third code used: claim mode ends */
#define OD_SEC_ERR_LOCKED              0x0Eu   /* key unreadable: factory reset */
#define OD_SEC_ERR_WRONG_TRANSPORT     0x0Fu   /* SEC_CLAIM / AUTH / KEY over LAN */

/* --------------------------------------------------------------------------
 * 4f. RAW-SPI errors -- scope: CMD_SPI_RAW (0x0084) ONLY.
 *     NACK frame: [0xFF][0x84][err][sub]  (4th byte echoes the sub-opcode).
 * -------------------------------------------------------------------------- */
#define OD_ERR_SPI_RAW_BAD_ARGS        0x01u   /* missing/short args */
#define OD_ERR_SPI_RAW_NOT_OPEN        0x02u   /* CMD/DATA/BUSY/RESET without OPEN */
#define OD_ERR_SPI_RAW_NO_CONFIG       0x03u   /* no display configured */
#define OD_ERR_SPI_RAW_PANEL           0x04u   /* panel bring-up / bad panel type */
#define OD_ERR_SPI_RAW_UNKNOWN_SUB     0x05u

/* ==========================================================================
 * SECTION 5 -- NFC SUB-PROTOCOL (rides CMD_NFC_ENDPOINT 0x0083)
 * ========================================================================== */

/* NFC sub-command (request payload byte 0). */
#define NFC_SUB_READ                   0x00u
#define NFC_SUB_WRITE                  0x01u   /* single-shot write */
#define NFC_SUB_WRITE_START            0x10u   /* begin chunked write */
#define NFC_SUB_WRITE_DATA             0x11u   /* append chunk */
#define NFC_SUB_WRITE_END              0x12u   /* commit chunked write */

/* NFC record types (rec_type field). Wire bytes an agent must ground on --
 * kept here (not in per-repo constants) for that reason. */
#define OD_NFC_REC_TEXT                0u
#define OD_NFC_REC_URI                 1u
#define OD_NFC_REC_WELL_KNOWN_RAW      2u
#define OD_NFC_REC_MIME                3u
#define OD_NFC_REC_RAW_NDEF            4u

/* NFC IC (tag chip) selector. */
#define OD_NFC_IC_AUTO                 0u
#define OD_NFC_IC_TNB132M              1u

/* NFC response SUB-STATUS (3rd byte of a 0x83 response, AFTER the
 * [status][echo] pair). This is a DIFFERENT field from the opcode echo; the
 * value 0x82 here means "chunk accepted" and is UNRELATED to the retired
 * 0x0082 NFC opcode. */
#define NFC_STATUS_READ_DATA           0x80u   /* [.. 0x80][rec_type][len:2 BE][data] */
#define NFC_STATUS_WRITE_COMMITTED     0x81u   /* single write / chunk END committed */
#define NFC_STATUS_CHUNK_ACCEPTED      0x82u   /* WRITE_START or WRITE_DATA accepted */

/* NFC NACK error codes (4th byte of [0xFF][0x83][0xFF][err]). */
#define NFC_ERR_MALFORMED              0x01u   /* malformed / short frame */
#define NFC_ERR_READ_FAILED            0x02u   /* tag read failed */
#define NFC_ERR_TAG_WRITE_FAILED       0x03u   /* tag write failed */
#define NFC_ERR_UNKNOWN_SUBCMD         0x04u   /* unknown sub-command byte */
#define NFC_ERR_INVALID_REC_TYPE       0x05u   /* rec_type not in OD_NFC_REC_* */
#define NFC_ERR_BAD_TOTAL_LEN          0x06u   /* total_len == 0 or > 512 */
#define NFC_ERR_CHUNK_NO_START         0x07u   /* DATA/END without active START (or wrong connection) */
#define NFC_ERR_CHUNK_OVERFLOW         0x08u   /* chunk would exceed total_len */
#define NFC_ERR_END_LEN_MISMATCH       0x09u   /* END with received != total_len */

/* ==========================================================================
 * SECTION 6 -- PIPE SLIDING-WINDOW WIRE CONSTANTS (0x0080..0x0082)
 * ========================================================================== */
#define PIPE_VERSION                   0x01u   /* carried in 0x80 request/response ver field */
#define PIPE_FLAG_COMPRESSED           0x01u   /* flags bit0: streamed bytes are zlib-compressed */
#define PIPE_FLAG_PARTIAL              0x02u   /* flags bit1: partial-region refresh */
#define PIPE_MAX_FRAME                 244u    /* max on-wire frame size (GATT write ceiling) */
#define PIPE_FRAME_OVERHEAD            3u      /* plaintext 0x81 header: cmd(2) + seq(1) */
#define PIPE_ACK_MASK_BITS             32u     /* SACK ack_mask width in bits */
#define OD_PIPE_MAX_PAYLOAD            244u    /* max payload buffer used by pipe/NFC responses */

/* ==========================================================================
 * SECTION 7 -- CHUNK / SIZE BUDGETS
 * ========================================================================== */
#define OD_BLE_MAX_FRAME               256u    /* max BLE ATT MTU: opcode(1) + handle(2) + value, inclusive; usable single-write value is OD_BLE_MAX_FRAME - 3 = 253 (BLE peer of OD_LAN_MAX_FRAME) */
#define CONFIG_CHUNK_SIZE              200u    /* max config data bytes per chunk */
#define CONFIG_CHUNK_SIZE_WITH_PREFIX  202u    /* first chunked CONFIG_WRITE payload: total(2) + 200 */
#define MAX_CONFIG_CHUNKS              20u     /* upper bound on config chunks in a write */
#define MAX_RESPONSE_DATA_SIZE         100u    /* max bytes in a single notification frame */

/* ==========================================================================
 * SECTION 8 -- ENCRYPTION ENVELOPE (wire-visible sizes)
 * ==========================================================================
 * Envelope: [cmd:2 BE][nonce:16][ciphertext][tag:12]; inner plaintext is
 * [len:1][payload]; AAD = the 2 opcode bytes; AEAD = AES-128-CCM.
 * NOTE: this AES-CCM envelope applies to the BLE transport (and plaintext LAN).
 * On the TLS-PSK LAN channel it MUST NOT be applied -- see SECTION 9 rule 4
 * (origin-gated decrypt: the dispatcher decides by the frame's ORIGIN transport,
 * not the global isEncryptionEnabled() flag).
 * ========================================================================== */
#define BLE_CMD_HEADER_SIZE            2u      /* opcode bytes (also the AAD length) */
#define ENCRYPTION_NONCE_SIZE          16u     /* envelope nonce (CCM nonce = bytes 3..15) */
#define ENCRYPTION_TAG_SIZE            12u     /* CCM authentication tag length */

/* ==========================================================================
 * SECTION 9 -- NETWORK TRANSPORT (LAN)
 * ==========================================================================
 * The OpenDisplay command set can also ride a LAN (WiFi) TCP transport, in
 * addition to BLE. This section is the implement-from-this-file-alone contract
 * for that transport. It is ADDITIVE: it introduces no new opcodes and no
 * struct fields -- the same SECTION 1 commands / SECTION 2 responses travel
 * inside a framed TCP stream. BLE-only peers are unaffected.
 *
 * FRAME FORMAT
 *   Each application message is length-prefixed on the TCP byte stream:
 *       [len:2 LE][payload]
 *     - len     : 16-bit LITTLE-ENDIAN byte count of the payload that follows.
 *     - payload : one command/response frame, EXACTLY as on BLE but WITHOUT the
 *                 GATT MTU segmentation -- i.e. [cmd_hi][cmd_lo][payload...] for
 *                 a request, [status][cmd_echo][data...] for a response.
 *     - The complete WIRE frame (2-byte prefix + payload) MUST NOT exceed
 *       OD_LAN_MAX_FRAME (4096); equivalently, valid payload length is
 *       1..OD_LAN_MAX_PAYLOAD (= OD_LAN_MAX_FRAME - 2 = 4094). len == 0 is
 *       invalid; len > OD_LAN_MAX_PAYLOAD MUST be rejected and the connection
 *       dropped. Capping the WIRE frame (not the payload) at a power of two is
 *       deliberate: receiver buffers sized in wire bytes divide evenly.
 *   A reader MUST handle partial and coalesced TCP reads: read exactly 2 bytes
 *   for len, then exactly len bytes for the payload.
 *
 * NORMATIVE RULES
 *   (1) MODE / PORT SELECTION -- one channel, chosen by the firmware predicate
 *       isEncryptionEnabled() (SecurityConfig.encryption_enabled == 1 AND a
 *       non-zero 16-byte master key):
 *         - false -> PLAINTEXT framed TCP on the configured WifiConfig.server_port
 *                    (default OD_LAN_TCP_PORT if server_port == 0) ONLY.
 *         - true  -> TLS-PSK on the DERIVED port server_port + 1
 *                    (default OD_LAN_TLS_PORT == OD_LAN_TCP_PORT + 1) ONLY.
 *       A flag == 1 with a blank/all-zero key is NOT "encrypted" -- it falls back
 *       to plaintext. The two modes are MUTUALLY EXCLUSIVE: exactly one port is
 *       served at a time. Clients learn the live port from the mDNS SRV record
 *       (see rule 6) or authoritatively via CONFIG_READ (0x26): read server_port,
 *       add 1 for the TLS port.
 *   (2) NO PIPE ON LAN -- the sliding-window image PIPE (0x0080 / 0x0081 / 0x0082,
 *       SECTION 6) MUST NOT be used on this transport; TCP already provides
 *       ordered, reliable, flow-controlled delivery. Stream image data via
 *       DIRECT_WRITE with chunks of at most OD_LAN_MAX_PAYLOAD - 2 data bytes.
 *   (3) ONE CLIENT AT A TIME -- the device serves a single client across BLE and
 *       LAN. A further TCP connection is REFUSED: the device closes it at once
 *       and keeps the current client; the refused client retries later
 *       (corrected in 2.9: this rule used to say a new connection EVICTS the
 *       prior one, which no firmware does). Clients MAY stay persistently connected;
 *       the server drops a client only after OD_LAN_READ_TIMEOUT_S with no
 *       traffic. Any valid command resets the idle timer.
 *   (4) TLS-PSK / NO DOUBLE ENCRYPTION -- on the encrypted channel the PSK is
 *       DERIVED from the SecurityConfig master key via the existing CMAC KDF
 *       (the same key derivation used elsewhere); prefer an ECDHE-PSK
 *       ciphersuite. The TLS handshake IS the authentication: the app-layer
 *       AUTHENTICATE (0x50) exchange is NOT used on this port. There is NO double
 *       encryption -- INSIDE the TLS tunnel, frames are PLAINTEXT opcode frames
 *       and the app-layer AES-CCM envelope (SECTION 8) MUST NOT be applied. The
 *       dispatcher MUST gate app-layer decrypt/encrypt on the frame's ORIGIN
 *       transport (TLS-origin bypasses the AEAD envelope; BLE-origin keeps it),
 *       NOT on the global isEncryptionEnabled() flag.
 *   (5) IDENTITY -- the BLE MAC is the cross-transport identity anchor. The BLE
 *       manufacturer-specific data (MSD) is VOLATILE telemetry, NOT identity.
 *       Correlate a discovered LAN device to its BLE identity via the `mac` mDNS
 *       TXT key (rule 6); the IP address is only a locator, never an identity.
 *   (6) DISCOVERY -- mDNS / DNS-SD. Service OD_LAN_MDNS_SERVICE
 *       ("_opendisplay._tcp"; FQDN "_opendisplay._tcp.local."). TXT record keys:
 *         mac : REQUIRED. The advertised BLE address, lowercase colon-separated
 *               (e.g. "aa:bb:cc:dd:ee:ff") -- this is the ADVERTISED BLE address,
 *               NOT the eFuse / WiFi MAC.
 *         tls : REQUIRED. "0" or "1"; mirrors isEncryptionEnabled() (1 = the
 *               served channel is TLS-PSK on server_port + 1).
 *         fw  : RECOMMENDED. Firmware version "major.minor".
 *         cm  : RECOMMENDED. communication_modes, 2 lowercase hex digits.
 *         id  : OPTIONAL. device_id, 8 hex digits.
 *         pv  : OPTIONAL. protocol version (e.g. "2.2").
 *         msd : EXISTING. 28 lowercase hex digits of volatile telemetry; throttle
 *               republish to >= 400 ms.
 *       The SRV record port MUST equal the ACTIVE mode's port: server_port when
 *       tls == 0, server_port + 1 when tls == 1. On a config change that flips
 *       isEncryptionEnabled(), the device MUST re-register the service on the new
 *       port (and update the `tls` TXT) so clients converge on the live channel.
 * ========================================================================== */
#define OD_LAN_TCP_PORT                2446u   /* DEFAULT plaintext port; live port = WifiConfig.server_port (this default if 0) */
#define OD_LAN_TLS_PORT                2447u   /* DEFAULT TLS-PSK port; DERIVED live = server_port + 1 (== OD_LAN_TCP_PORT + 1) */
#define OD_LAN_MAX_FRAME               4096u   /* max WIRE frame: [len:2 LE] prefix + payload, inclusive */
#define OD_LAN_MAX_PAYLOAD             4094u   /* max payload bytes after the prefix; == OD_LAN_MAX_FRAME - 2 */
#define OD_LAN_MDNS_SERVICE            "_opendisplay._tcp"  /* DNS-SD service; FQDN "_opendisplay._tcp.local." */
#define OD_LAN_READ_TIMEOUT_S          30u     /* idle timeout: drop a client after this many seconds of no traffic */

/* ==========================================================================
 * SECTION 10 -- SEC2 SEALED RECORDS (firmware 3.x)
 * ==========================================================================
 * Firmware 3.x (Firmware_Unified) replaces the SECTION 8 envelope and the
 * 0x0050 handshake with SEC2. A claimed device opens a session with
 * CMD_SEC_AUTH (0x0056); from then on every frame on that connection is a
 * sealed record, AES-128-CCM with a 12-byte tag:
 *
 *   H->D  [cmd_hi][cmd_lo][ctr:4 LE][C][T:12]
 *         a = 0x02 || cmd_hi || cmd_lo,  p = the command payload
 *   D->H  [0xE5][ctr:4 LE][C][T:12]      (OD_SEC2_SEALED_STATUS)
 *         a = 0x02 || 0xE5,  p = the whole plaintext response frame
 *         [status][cmd_echo][data...]
 *   nonce13 = dir:1 || ctr:4 LE || 0x00 * 8,  dir 0x48 'H' / 0x44 'D';
 *   one key and one counter per direction; the first frame uses counter 1.
 *
 * Sealed frames are never fragmented: len + 3 <= ATT MTU. Overhead is 18 B
 * host->device and 17 B device->host. Empty payloads are legal. Three bad
 * tags tear the session down. Plaintext in every state, inside a session too:
 * AUTHENTICATE, SEC_STATUS, SEC_CLAIM, SEC_AUTH, FIRMWARE_VERSION, READ_MSD,
 * READ_IDENT; on a claimed device every other
 * opcode without a live session gets [0x00][cmd_lo][0xFE]. On a claimed
 * device, plaintext LAN answers SESSION_REQUIRED; LAN uses TLS-PSK with a
 * key derived from the device key (SECTION 9 rule 4 applies with that key).
 * 0x0050 on 3.x answers AUTH_STATUS_V2_REQUIRED (claimed) or
 * AUTH_STATUS_NOT_CONFIG (unclaimed). Key derivation, the record rules and
 * the session lifetime: Firmware_Unified docs/SECURITY_V2.md sections 9-12.
 *
 * Record-layer NACKs travel inside a sealed D->H frame as
 * [0xFF][cmd_lo][code]. The gate also sends code 0x00 when it cannot open
 * a frame due to a crypto error or lack of room.
 * The claim-mode refusal is a dispatcher refusal like the 0xFE oversize one:
 * [0xFF][cmd_lo][0xFD], plaintext on an unclaimed device, sealed after a
 * claim. 0xF4 is reserved and never sent.
 * ========================================================================== */
#define OD_SEC2_SEALED_STATUS          0xE5u   /* first byte of a sealed D->H frame */
#define OD_SEC_NACK_RECORD             0xF1u   /* record malformed */
#define OD_SEC_NACK_REPLAY             0xF2u   /* counter not above the last accepted */
#define OD_SEC_NACK_INTEGRITY          0xF3u   /* tag check failed */
#define OD_GATE_CLAIM_MODE             0xFDu   /* refused: the device is in claim mode */
#define OD_SEC2_SEALED_OVERHEAD_H2D    18u     /* cmd 2 + ctr 4 + tag 12 */
#define OD_SEC2_SEALED_OVERHEAD_D2H    17u     /* status 1 + ctr 4 + tag 12 */

/* ==========================================================================
 * SECTION 11 -- OPENDISPLAY (THE STANDARD)
 * ==========================================================================
 * OPENDISPLAY is the smallest feature set every display and every client
 * supports. Every feature beyond it is an EXTENSION (11.8) with a signal a
 * client can test. A display "supports OpenDisplay" plus a list of
 * extensions. OpenDisplay FIRMWARE (Firmware_Unified, Firmware_NRF) is one
 * implementation; other vendors' firmware may implement the standard too
 * (11.7). Byte layouts of every packet named here: opendisplay_structs.h (S).
 *
 * 11.0 TERMS AND CONFORMANCE
 *   Display = the firmware on the device. Client = anything that uploads an
 *   image. Mode 0 = the plain full-frame write 0x0070/0x0071/0x0072 with the
 *   default refresh. Bufferless = the display writes bytes into controller
 *   RAM in arrival order and never holds a frame. A frame here is one wire
 *   message ([cmd_hi][cmd_lo][payload] or [status][cmd_lo][data]).
 *   - A CONFORMING display meets every display MUST in 11.1, and states it
 *     by reporting READ_IDENT proto_minor >= OD_STANDARD_PROTO_MINOR (9).
 *     Firmware MUST NOT report 9 or more before it meets 11.1.
 *   - A CONFORMING client meets every client MUST in 11.2.
 *   - OLD FIRMWARE is Firmware_Unified 3.0.0-3.3.x and Firmware_NRF 3.0.1.
 *     It does not fully conform, and clients MUST still work with it. The one
 *     exception is retired colour scheme 8, which conforming clients refuse.
 *     2.x firmware is out of scope.
 *
 * 11.1 DISPLAY
 *   MUST
 *   (1) ADVERTISE BLE manufacturer-specific data, company id 0x2446, in the
 *       16-byte S MsdAdvertisement layout. Offsets count the 2-byte company
 *       id (most BLE APIs strip it: subtract 2). Bytes 2-12 dynamic (zeros
 *       when unused); 13 temperature as (T degC + 40) x 2; 14 battery voltage
 *       low 8 bits, 10 mV units; 15 status: bit 0 battery bit 8, bit 2 claim
 *       mode, bit 3 session required.
 *   (2) GATT: service 0x2446 with one characteristic 0x2446 supporting write,
 *       write-without-response and notify. Reply only by notification, and
 *       only once the client enabled it. Support ATT MTU 247 and accept
 *       frames up to 244 bytes; a larger MTU MAY be negotiated. A frame over
 *       244 bytes is answered [0xFF][cmd_lo][0xFE] or rejected at ATT level.
 *   (3) LAN while WiFi is configured (0x26 present and communication_modes
 *       bit 2): 11.4.
 *   (4) ANSWER 0x0043 and 0x0046 in the SECTION 1 shapes. IDENT carries one
 *       record per 0x20 packet plus the tail [flags][max_config:2]
 *       [max_seq_steps:2][escapes][board_len][board]. Without extensions:
 *       flags 0, max_seq_steps 0, escapes 0; max_config 0 when the config is
 *       read-only. Neither command is ever gated.
 *   (5) ANSWER 0x0040 with the stored config in the S "Configuration" TLV
 *       container, frames of at most 100 bytes,
 *       [0x00][0x40][chunk:2][total:2 on chunk 0][data]. No config:
 *       [0xFF][0x40][0x00][0x00].
 *   (6) CONFIG CONTENTS: a valid CRC-16/CCITT-FALSE; packets 0x01, 0x02, 0x04
 *       and at least one 0x20, all before any packet with id above 0x2D.
 *       Mode 0 addresses the 0x20 with instance_number 0 (and the 0xB1 of the
 *       same instance). In that 0x20: pixel_width / pixel_height are the
 *       native controller orientation; rotation valid; color_scheme a
 *       standard scheme (11.6); the frame layout (bytes 33-41) valid per
 *       11.5; bytes 42-45 zero.
 *   (7) ACCEPT MODE 0, UNCOMPRESSED.
 *       [0x00][0x70] -> [0x00][0x70] on success. A START with 1-3 payload
 *       bytes -> [0xFF][0x70]. Full-frame START follows the decision order
 *       in CMD_FLASH_PRELOAD, including its required 0x0A refusals.
 *       Each [0x00][0x71][1..230 bytes] -> [0x00][0x71] within 5 s.
 *       For a panel upload the bytes go to controller RAM in arrival
 *       order, routed by the declared layout. An armed upload writes the
 *       frame to the selected slot instead.
 *       [0x00][0x72][0x00] -> [0x00][0x72]. A missing refresh byte means 0.
 *       A non-zero refresh byte and the etag tail belong to extensions,
 *       and a display without them treats both as 0.
 *       For a panel upload, follow with a full refresh and [0x00][0x73]
 *       when done or [0x00][0x74] if BUSY never released, either within 120 s
 *       of the END. For a stored upload, these report the slot commit, as
 *       defined by CMD_FLASH_PRELOAD. Frame size: 11.5.
 *   (8) NEVER END AN UPLOAD BY ITSELF: wait for the client's 0x72.
 *   (9) REFUSE BAD UPLOADS. END with fewer bytes than the frame size ->
 *       [0xFF][0x72], for every scheme; bytes beyond the frame size are
 *       dropped. Zero-length DATA, or DATA / END with no upload in progress
 *       (including DATA from a link whose transfer another client's START
 *       aborted) -> [0xFF][0x71] / [0xFF][0x72]. A DATA or END NACK during
 *       an upload aborts it. For START, see rule (11).
 *  (10) REFUSE COMPRESSION IT CANNOT TAKE. A START with 4 or more payload
 *       bytes is compressed; refuse it with [0xFF][0x70] when
 *       transmission_modes bits 0 and 1 are both clear, or when the display
 *       cannot inflate.
 *  (11) ALLOW START TO REPLACE A TRANSFER. An admitted full-frame START
 *       aborts the current transfer at step 3 of the CMD_FLASH_PRELOAD
 *       decision order. Disconnect also aborts its transfer.
 *  (12) BE OPEN WITHOUT A KEY WHEN UNCLAIMED, except in claim mode (MSD
 *       status bit 2), where uploads get [0xFF][0x70][0xFD]. OpenDisplay
 *       firmware enters claim mode for up to 10 minutes after a first flash.
 *  (13) IDENTIFY THIRD-PARTY FIRMWARE (11.7). A display that does not run
 *       OpenDisplay firmware answers 0x0046 with fw_target 0x80
 *       (OD_IDENT_TARGET_THIRD_PARTY) and board_len 0; reports 0x0043 major
 *       >= 3 (its own version in minor.patch and the SHA text); reports
 *       ManufacturerData.firmware_flags bit 0 THIRD_PARTY on every 0x0040
 *       read, from firmware, whatever was written; and uses its registered
 *       manufacturer_id, or 0 (DIY). If it refuses config writes it sets bit 1
 *       CONFIG_READ_ONLY and answers 0x0041 / 0x0042 with
 *       [0xFF][0x41|0x42][0x02][0x00] and 0x0045 with [0xFF][0x45].
 *   SHOULD
 *   (1) Put the 16-bit UUID 03 03 46 24 in the scan response, and the name
 *       "OD" + 6 hex digits in the advertisement.
 *   (2) Refuse full-frame Direct START with [0xFF][0x70][0x08][0x00]
 *       (needs drive data) or [0xFF][0x70][0x09][0x00] (panel busy) where
 *       applicable. For other refusals, see rules (7), (10) and (12).
 *   (3) Answer an opcode it does not implement with [0xFF][cmd_lo].
 *   (4) Abort an upload that has received no DATA for 60 s.
 *   (5) Present a linear frame where the controller allows it; layout
 *       quirks are the last resort.
 *   MAY: any extension (11.8). An extension that is present MUST behave as
 *   specified, in particular:
 *   - COMPRESSION: zlib (RFC 1950), window at most 9 bits (CINFO <= 1), no
 *     preset dictionary, as [0x00][0x70][size:4 LE][zlib...] with at most 200
 *     zlib bytes inline; size equals the frame size. A display that inflates
 *     sets transmission_modes bit 0 (bit 1 is a deprecated alias that
 *     writers leave clear).
 *   - SECURITY (SEC2, SECTION 10) signals its state: MSD bit 2 claim mode,
 *     MSD bit 3 claimed, IDENT flags 0x08 / 0x10 / 0x20, mDNS tls=1 when
 *     claimed, refusals [0x00][cmd_lo][0xFE] and [0xFF][cmd_lo][0xFD]. It
 *     never gates 0x0043 or 0x0046. Third-party firmware may implement it
 *     on the same terms.
 *
 * 11.2 CLIENT
 *   MUST
 *   (1) TRANSPORTS: BLE, LAN or both; every rule applies to each one it
 *       implements. BLE: do not require the service UUID in the
 *       advertisement; SHOULD match on MSD 0x2446 (a browser may only be able
 *       to match the name prefix "OD"). LAN: discover by mDNS
 *       "_opendisplay._tcp".
 *   (2) BLE CONNECTION: before the first command, find characteristic 0x2446
 *       by UUID and enable notifications. DATA chunks up to 230 bytes need no
 *       MTU read (displays support 247); a client whose own stack ends up
 *       with a smaller MTU chunks at MTU - 5.
 *   (3) FLOW: one command per write, then wait for its reply. Time out on
 *       every wait, never wait forever. Minimum timeouts: START 10 s, each
 *       DATA 30 s, END 90 s, panel 0x73 / 0x74 after END 130 s. See
 *       CMD_FLASH_PRELOAD for armed START and store completion timeouts.
 *   (4) IDENTIFY with 0x0046. If old firmware answers [0xFF][0x46] or nothing
 *       within 2 s, carry on without it and treat the display as having no
 *       security unless MSD bits or a refusal frame say otherwise. With
 *       fw_target 0x80, derive no protocol behaviour from 0x0043.
 *   (5) SECURITY (the client has no keys): before uploading, stop with a
 *       clear message when MSD bit 2 or 3 is set (where the platform exposes
 *       advertisement data), IDENT flag 0x10 or 0x20 is set, mDNS tls=1, or
 *       any reply is exactly [0x00][cmd_lo][0xFE] or [0xFF][cmd_lo][0xFD].
 *       Claim mode means "setup in progress, try later"; claimed means "needs
 *       the owner's key".
 *   (6) READ THE CONFIG with 0x0040: reassemble by chunk number up to total,
 *       dropping exact repeats; [0xFF][0x40][0x00][0x00] or total 0 = no
 *       config, cannot upload; walk legacy packets (0x01-0x2D) by their fixed
 *       sizes and skip 0x80+ packets by their length; REQUIRE 0x01, 0x02, 0x04
 *       and 0x20; use the 0x20 with instance_number 0 and the 0xB1 of the same
 *       instance. The CRC MAY be checked; a mismatch SHOULD be logged, not
 *       fatal.
 *   (7) USE from 0x20: pixel_width (offset 4), pixel_height (6), rotation
 *       (14), color_scheme (21), transmission_modes bits 0-1 (22), frame
 *       layout (33-41), reserved (42-45). From 0xB1: code_map (body offset
 *       7), for BWRY, and for GRAY4 only with panel_flags bit 2 (11.6). From
 *       0x02: manufacturer_id and firmware_flags (byte 16). Everything else
 *       MAY be ignored.
 *   (8) REFUSE WITH A MESSAGE (never send a guessed frame) when the scheme is
 *       one it does not implement, or is 8, 9 or 10; the frame layout is
 *       invalid (11.5) or non-linear on firmware that does not honour it
 *       (11.5); or any of bytes 42-45 is non-zero.
 *   (9) PACK THE FRAME: rotate the source clockwise by rotation x 90 degrees,
 *       fit it to native w x h; map pixels to codes (11.6); pack MSB-first,
 *       rows padded with zero bits, applying the frame layout (11.5); send
 *       two-plane schemes as plane 0 then plane 1.
 *  (10) SEND [0x00][0x70] (no payload unless compressing), then exactly the
 *       frame size in DATA chunks of at most 230 bytes on BLE or 4092 on LAN,
 *       then [0x00][0x72][0x00].
 *  (11) ACCEPT OLD-FIRMWARE VARIATIONS for panel uploads: a [0x00][0x72]
 *       in place of the last [0x00][0x71] (auto-END: send no END, wait for
 *       0x73 / 0x74); a late [0x00][0x72] just before [0x00][0x73]. For a
 *       panel upload, 0x73 means "the display reports a refresh". Restart a
 *       panel upload from START after any NACK to 0x70-0x72.
 *       For a stored upload, 0x73 reports a successful slot commit. Follow
 *       CMD_FLASH_PRELOAD. Disable every automatic retry and fallback for
 *       that upload, including PIPE to Direct and compressed to
 *       uncompressed. Stop on a refused, lost or malformed armed START
 *       reply. Begin any retry with a new PRELOAD. Follow the disarm rule
 *       before a panel START after a confirmed or uncertain arm.
 *  (12) MAP REFUSALS: [0xFF][0x70][0x08][0x00] the display needs a config
 *       update; [0xFF][0x70][0x09][0x00] busy, retry a panel upload once
 *       after >= 5 s; [0xFF][0x70|0x80][0x0A][0x00] invalidated arm
 *       or slot open failed, see CMD_FLASH_PRELOAD;
 *       [0xFF][0x41|0x42][0x02][0x00] configuration is read-only;
 *       [0xFF][0x41|0x42|0x45][0x01][0x00] config busy, back off and
 *       restart the whole write from 0x0041 or resend 0x0045. Treat
 *       config BUSY as transient;
 *       [0xFF][cmd_lo][0xFE] (3 bytes) frame too long, a client bug;
 *       [0xFF][cmd_lo] (2 bytes) refused or unknown command; any other 0xFF:
 *       fail. Restart a panel upload from START next time. Retry a stored
 *       upload only with a new CMD_FLASH_PRELOAD.
 *  (13) RESPECT firmware_flags when offering config writes, presets,
 *       firmware updates or factory reset (an upload-only client MAY ignore
 *       them): 11.7. When writing 0x02 back to the same device, keep byte 16
 *       as read.
 *   SHOULD: read 0x0043 for diagnostics; read the MSD bits before connecting,
 *   so a claim-mode or claimed device is skipped without a connection;
 *   implement every standard scheme (11.6); show the manufacturer and the
 *   firmware version for a THIRD_PARTY display.
 *   MAY: compress (zlib, window <= 9 bits) only when transmission_modes
 *   bit 0 or bit 1 is set. A panel upload may retry once uncompressed on
 *   [0xFF][0x70]. A stored upload stops on a refused, lost or malformed
 *   armed START reply and retries only with a new CMD_FLASH_PRELOAD.
 *   Use any other extension only when its signal (11.8) is present.
 *
 * 11.3 OLD FIRMWARE: WHICH ONES HONOUR THE FRAME LAYOUT
 *   A display honours DisplayConfig bytes 33-41 when IDENT proto_minor >= 9,
 *   or fw_target is 0x01-0x06 and 0x0043 reports >= 3.2. With a non-zero
 *   layout and neither condition the client refuses; to decide, it MUST read
 *   0x0043. HALVES is refused (START [0xFF][0x70]) by today's Nordic and
 *   BG22 firmware.
 *
 * 11.4 LAN TRANSPORT (SECTION 9 carries the details)
 *   A display with WiFi MUST: register mDNS "_opendisplay._tcp" with TXT keys
 *   mac (the advertised BLE address, lower case, colons) and tls ("0"/"1");
 *   serve TCP on the SRV port -- WifiConfig.server_port (default 2446) in
 *   plaintext, or with tls=1 (Security extension, claimed) server_port + 1,
 *   TLS-PSK only, with no plaintext listener; frame each message as
 *   [len:2 LE][frame], len 1..4094, dropping the connection on a bad len;
 *   serve one client at a time across BLE and LAN, closing a further TCP
 *   connection at once; apply a 30 s idle timeout that does not run during a
 *   refresh; accept DATA chunks up to 4092 bytes; carry the BLE command set,
 *   without PIPE. While unclaimed this is an unauthenticated upload port on
 *   the LAN, for third-party displays too.
 *   A LAN client MUST read exactly len bytes per frame (partial and coalesced
 *   reads), and SHOULD send a command at least every 25 s while idle (not
 *   while it waits for 0x73).
 *
 * 11.5 FRAME LAYOUT AND FRAME SIZE (bufferless)
 *   DisplayConfig bytes 33-41 (S: FrameSplit, FrameScan, PlaneInvert,
 *   PixelPack, RowOrder) say in which order the display wants the frame
 *   bytes; all zero is the linear frame. Every quirk is in the standard:
 *   clients implement all of them, displays may declare any.
 *   - frame_split HALVES: part 0 = columns [0, pw), part 1 =
 *     [stride, stride + pw); columns >= w are the mapped white code ((1,0)
 *     for two-plane); parts are sent one after the other. part_width 0 =
 *     pixel_width / 2; part_stride 0 = part_width.
 *   - frame_scan: COLUMN_MAJOR 1, MIRROR_X 2, MIRROR_Y 4, LSB_FIRST 8,
 *     applied to each part as named.
 *   - plane_invert: bit 0 plane 0, bit 1 plane 1; XOR that plane with 0xFF.
 *   - pixel_pack NIBBLE: the 2-bit code in the low bits of a nibble, high
 *     nibble = left pixel.
 *   - row_order FOLD: rows h-1, 0, h-2, 1, ...; INTERLEAVE: for each x,
 *     code(x, y+1) then code(x, y).
 *   ORDER, per part: MIRROR_X, MIRROR_Y, row order, pack (LSB_FIRST,
 *   NIBBLE), COLUMN_MAJOR, plane_invert. Then concatenate the parts, then
 *   the planes.
 *   FRAME SIZE: cell_bits = 4 with NIBBLE, else the scheme's bpp;
 *   row_bytes = ceil(part_width x cell_bits / 8), part_width = pixel_width
 *   without HALVES; frame_bytes = planes x parts x row_bytes x pixel_height,
 *   planes = 2 for BWR / BWY / GRAY4, parts = 2 with HALVES. COLUMN_MAJOR and
 *   the row orders change the order, not the size.
 *   VALID COMBINATIONS (anything else is invalid; the display refuses it at
 *   START with [0xFF][0x70], the client before sending):
 *   - every value and bit is defined; bytes 42-45 are zero;
 *   - NIBBLE only for 2-bpp schemes;
 *   - INTERLEAVE only with 2-bit cells, an even pixel_height, no
 *     COLUMN_MAJOR, no NIBBLE, and part_width x 2 % 8 == 0;
 *   - HALVES only for one-plane schemes, with part_width x cell_bits % 8 ==
 *     0, part_stride x cell_bits % 8 == 0 and part_stride < pixel_width;
 *   - COLUMN_MAJOR needs part_width x cell_bits % 8 == 0;
 *   - plane_invert bit 1 only for two-plane schemes;
 *   - part_width and part_stride are 0 without HALVES.
 *
 * 11.6 STANDARD SCHEMES AND PIXEL ENCODING
 *   scheme        bpp/planes  codes                               all-white
 *   0 MONO        1/1         0 black, 1 white                    FF
 *   1 BWR         1/2         plane 0 white bit, plane 1 red bit;  FF then 00
 *                             red = (1,1)
 *   2 BWY         1/2         as BWR; yellow = (0,1)               FF then 00
 *   3 BWRY        2/1         0 K, 1 W, 2 Y, 3 R, then code_map    55 (identity)
 *   4 BWGBRY      4/1         0 K, 1 W, 2 Y, 3 R, 5 B, 6 G;        11
 *                             high nibble = left pixel
 *   5 GRAY4       1/2         level 0 black .. 3 white -> 2-bit    per map
 *                             code; plane 0 = bit 0, plane 1 = bit 1
 *   6 GRAY16      4/1         0 black .. 15 white                  FF
 *   BWRY: code = code_map[colour] when the 0xB1 is present, else identity.
 *   GRAY4: code = code_map[level] when 0xB1 panel_flags bit 2
 *   (OD_PANEL_FLAG_GRAY4_MAP) is set; otherwise (3,2,1,0) for panel_ic
 *   0x0028 / 0x0048 and (3,1,2,0) for every other panel. Third-party GRAY4
 *   displays MUST set the bit. SEVEN_COLOR (7) and RGB (100-102) are the
 *   "additional colour schemes" extension; 8 (retired), 9 and 10 are never
 *   a DisplayConfig scheme.
 *
 * 11.7 THIRD-PARTY FIRMWARE AND READ-ONLY CONFIG
 *   ManufacturerData (0x02) byte 16 is firmware_flags (S): bit 0
 *   OD_FW_FLAG_THIRD_PARTY, bit 1 OD_FW_FLAG_CONFIG_READ_ONLY. The vendor is
 *   manufacturer_id; the version is 0x0043.
 *   TRUST ORDER: fw_target decides. 0x80 means third-party, whatever byte 16
 *   says. 0x01-0x06 means OpenDisplay firmware: the client ignores
 *   THIRD_PARTY there and offers to clear it (a copied config).
 *   WHAT A CLIENT MAY OFFER:
 *     display                          config   presets/  OD firmware factory
 *                                      write    drive     update      reset
 *     third-party, READ_ONLY set       no       no        no          no
 *     third-party, READ_ONLY clear     yes (1)  no        no          no
 *     OpenDisplay fw, READ_ONLY set    no       no        yes         yes (2)
 *     OpenDisplay fw, READ_ONLY clear  yes      yes       yes         yes
 *     (1) plain packets only, with a warning. (2) clears the lock.
 *   A third-party display also MUST NOT accept OpenDisplay firmware-update
 *   commands (0x0051 ENTER_DFU, the SMP service).
 *   OpenDisplay firmware (from 2.9) refuses ([0xFF][0x41][0x00][0x00]) a
 *   config whose 0x02 has THIRD_PARTY set, and honours CONFIG_READ_ONLY as a
 *   lock: writes get [0xFF][0x41|0x42][0x02][0x00] until a factory reset or
 *   a reflash clears it.
 *
 * 11.8 EXTENSIONS (a client MUST NOT use one unless its signal is present)
 *   extension            adds                                  signal
 *   Compression          zlib mode-0 upload                    0x20 transmission_modes bit 0
 *   Security (SEC2)      claim, sessions, sealed frames, TLS   IDENT flag 0x08
 *   Configuration write  0x0041 / 0x0042 / 0x0045              0x02 firmware_flags
 *                                                              CONFIG_READ_ONLY clear
 *   Pipe transfer        0x0080-0x0082 windowed upload         0x20 transmission_modes bit 4
 *   Partial update       0x0076                                0x20 partial_update_support != 0
 *   Drive modes          0x0085, packets 0xAE-0xB1, 0xB0       IDENT flag 0x01 CONFIG_DRIVEN
 *   Firmware update      0x0051 ENTER_DFU, SMP, AppLoader      IDENT fw_target 0x01-0x06
 *   More colour schemes  SEVEN_COLOR (7), RGB (100-102)        color_scheme itself
 *   Device extras        buttons, sensors, LEDs, buzzer, deep  their config packets /
 *                        sleep, image store, NFC               opcodes
 *   There is no common capability field: each extension is detected from its
 *   own existing signal.
 * ========================================================================== */
#define OD_STANDARD_PROTO_MINOR        9u      /* READ_IDENT proto_minor >= this: the display
                                                * conforms to SECTION 11 (@since 2.9) */

#endif /* OPENDISPLAY_PROTOCOL_H */
