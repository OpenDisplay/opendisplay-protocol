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
 *   OD_PROTOCOL_VERSION 4.2  (MAJOR.MINOR; see VERSIONING POLICY below)
 *   LAST CHANGED        2026-12-27
 *
 *   SECTION 11 defines OPENDISPLAY, the standard: the smallest feature set
 *   every display and every client supports. SECTION 12 defines multi-pass
 *   image storage. SECTION 13 defines qualified image stores and SECTION 14
 *   defines ordered slideshow sources. SECTION 15 defines BLE claim.
 *   Discover extensions under 11.8.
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
 *   Unreleased (since 4.2)
 *     - Clarify DEEP_SLEEP 0x0053: a display on solar power sleeps like one
 *       on battery from firmware 3.6 on, and NOT_BATTERY then means neither
 *       of the two. No wire change.
 *
 *   4.2 (2026-12-23)  -- Joined melodies, long WiFi passwords, kept secrets
 *     - ADDITIVE: READ_IDENT level 11 covers the additions of 4.2.
 *     - ADDITIVE: OD_BUZZER_APPEND in the buzzer_instance byte of
 *       CMD_BUZZER (0x0077) starts a melody when the one that plays ends.
 *       A display without it refuses the frame with 0x02 and plays on.
 *       New error 0x07 OD_ERR_BUZZER_QUEUE_FULL.
 *     - ADDITIVE: WiFi passwords of up to 61 bytes. WifiConfig password_ext
 *       (opendisplay_structs.h 2.23) continues password.
 *     - BEHAVIOUR: a display of level 11 never returns a WiFi password or a
 *       FindMy key. CONFIG_READ shows which are stored, and a CONFIG_WRITE
 *       that carries an empty one keeps the stored one (SECTION 4j).
 *     - Document the 0x0077 error bytes that displays already send.
 *     - Clarify SECTION 15: the display enforces the claim and SEC_AUTH link
 *       minimums. A host that cannot read its limits sends the request and
 *       handles the refusal. No wire change.
 *
 *   4.1 (2026-12-19)  -- STORE mutations on unclaimed displays
 *     - ADDITIVE: an unclaimed display accepts ADOPT, INITIALIZE,
 *       WRITE_START, DISPLAY, ERASE, ERASE_ALL and SLIDESHOW_CONFIG in
 *       plaintext over BLE or LAN, outside claim mode. A claimed display
 *       also accepts them over LAN TLS. Earlier firmware refuses both
 *       with FORBIDDEN; 13.2 says how a host tells. Legacy 0x0049
 *       ERASE and a 0x004A arm follow on an unclaimed display's adopted
 *       store, or one whose ownership mark cannot be read. Anyone in
 *       Bluetooth range of an unclaimed display, or on its network, can
 *       replace or erase its stored images. No opcode, layout or
 *       READ_IDENT level changes.
 *     - Clarify historical claim layouts, syntax and retired flags.
 *
 *   4.0 (2026-12-16)  -- Direct BLE claim and whole-value SEC_AUTH
 *     - BREAKING: retire 0x0059, require complete 0x0056 values and
 *       install ownership via FINISH after 0x005A. SEC_STATUS reuses
 *       window and render fields only with the new capability.
 *     - Clarify BLE claim host waits, evidence for ownership decisions
 *       and retirement of live resources independently of storage.
 *     - READ_IDENT level 10 covers all applicable unreleased features
 *       since level 9. This supersedes the interim levels 10 through 15
 *       and ceiling of 15 below. Spec revisions and BLE claim discovery
 *       are independent of this feature level.
 *
 *   3.0 (2026-12-15)  -- BLE claim
 *     - BREAKING: withdraw legacy claim on 0x0055. Use direct BLE
 *       claim on 0x0059 (SECTION 15). SEC2 authentication is unchanged.
 *       READ_IDENT retains its independent feature ceiling of 15.
 *     - CHANGED (unreleased 2.13 and 2.14 extensions): factory reset erases
 *       only fixed raw stores and never touches removable media; a card
 *       keeps its files and /OD/OWNER.ODM and reads adopted again. The
 *       store erase is the image-store step of SEC2 reset stage 3,
 *       replacing its card deletion and image attempt counting, and
 *       resumes at boot with no attempt counter or reset identifier.
 *       An armed START rechecks ownership before opening the slot. Ownership mark kind
 *       0x02 is reserved and mark bytes 52-59 are reserved zero. 0x004E
 *       FLASH_SLOT_DETAIL and 0x004F FLASH_REINITIALIZE are withdrawn with
 *       their replies, the detail diagnostic and the named 0x004A PRELOAD
 *       forms; opcodes 0x004E and 0x004F are reserved. STORE SLOT_DETAIL
 *       defines its 18-byte detail itself, and multi-pass image storage is
 *       written only through STORE WRITE_START. Legacy 0x0049 ERASE and a
 *       0x004A arm on an adopted store refuse with [00][cmd_lo][FE] unless
 *       the device is claimed and the request passed the session gate;
 *       legacy commands never write the format sector or the mark. These
 *       extensions have not been released, so this needs no version bump.
 *     - CHANGED (unreleased 2.14 extension): ownership lives on the medium.
 *       The 2.14 store extension has not been released; its wire shapes
 *       may still change until it is, without a version bump, and
 *       READ_IDENT does not distinguish its revisions. ADOPT and INITIALIZE
 *       write a 64-byte ownership mark (13.5) in pages 1-15 of a raw
 *       store's format sector or in /OD/OWNER.ODM on a card; a store is
 *       adopted only while its mark names this device, medium and layout.
 *       INITIALIZE takes [R][expected_state][options], exactly 11 bytes;
 *       options bit 0 erases and verifies the whole image region. STORE
 *       state 0x06, subcommands 0x0C-0x0E, LIST capability bits
 *       0x0001-0x0004 and error code 0x0B are reserved and no longer sent;
 *       the reset outcome values and the 30-second reset confirmation
 *       window are withdrawn. Stores exposed through
 *       SECTION 13 keep no SECTION 12.3 recovery record. Factory reset
 *       keeps no store inventory or report: it erases each fixed format
 *       sector first, then the image region, resumes at boot up to three
 *       times and always finishes.
 *     - Doc: use multi-pass image storage and stored multi-pass playback
 *       for the extension. Named modes and arms still refer to explicit
 *       mode selection and the PRELOAD form carrying that mode.
 *     - CHANGED (unreleased 2.14 extension): STORE INITIALIZE (0x06) is one
 *       owner request [R][expected_state] -> [new R] that consumes an
 *       initialization offer from INFO. It replaces the two-step exchange
 *       of a 9-byte 0x06 body answered with 17 bytes, then a 17-byte 0x07
 *       body answered with a new R inside 30 seconds; 0x07 is reserved.
 *       Every R offered for INITIALIZE now covers the inspected format
 *       sector.
 *     - Doc: INFO BLANK is the SECTION 12.3 erased format sector proof, not
 *       a whole-region read.
 *     - Add each further wire-spec change here as it lands. On the next version
 *       bump, move these under a new "MAJOR.MINOR (YYYY-MM-DD)" heading.
 *
 *   2.15 (2026-12-13)  -- ordered slideshow sources
 *     - ADDITIVE: STORE SLIDESHOW_INFO and SLIDESHOW_CONFIG expose
 *       independently persisted owner source order, qualified navigation
 *       status and capability discovery. Optional board binding 0xB6 and
 *       ActionEffect 8 add qualified addresses to the config format.
 *     - COMPATIBILITY: STORE LIST readers ignore unknown capability bits.
 *       A bit they do not recognize cannot enable an operation.
 *
 *   2.14 (2026-12-13)  -- qualified image stores
 *     - ADDITIVE: optional 0x0058 STORE discovers configured image stores,
 *       qualifies operations by medium, and defines owner adoption,
 *       initialization, recovery and durable factory-reset reporting.
 *       Legacy command layouts and source selection are unchanged.
 *
 *   2.13 (2026-12-13)  -- named multipass image storage
 *     - ADDITIVE: 0x004E FLASH_SLOT_DETAIL and backend diagnostics, 0x004F
 *       FLASH_REINITIALIZE for owner-confirmed raw logical deletion, named
 *       PRELOAD, guarded 0x0085 STORE_ONLY and LIST's MEMBER state 0xF8.
 *     - BEHAVIOUR: checked raw identity and format recovery preserve
 *       possible map-only changes offline, and can allow read-only ordinary
 *       LIST and playback on a legacy map. Uncertain media reads, recovery
 *       records or selected-part identity can leave a store offline.
 *       Restore a valid matching config to recover access. Same-config
 *       clean v2 upgrades keep ordinary images without erasing. Authorized
 *       v1 migration destroys old images. Raw factory reset scrubs and
 *       verifies the superblock and entire slot area; unclaim keeps images.
 *     - BEHAVIOUR: refuse config writes that newly evict required indexed
 *       records, including writes from older clients. Allow checked
 *       same-overflow edits and restored coverage. Failed commits leave
 *       config and arms intact. Successful commits invalidate arms with
 *       their kind preserved and can change retained image availability.
 *     - BEHAVIOUR: ordinary PRELOAD and full START protect named space.
 *       A member refuses direct display and erase. Older firmware can
 *       reclaim raw ODM1 or replace ODF2/ODP2 files. Back up named images
 *       before downgrade. Ordinary ODSL and ODF1 formats are unchanged.
 *     - BEHAVIOUR: a named arm refuses full Direct or full PIPE START with
 *       0x0A, preserving the active transfer. It refuses unmarked drive
 *       START with 0x0B (OD_ERR_DRIVE_STORE_REFUSED), which also reports
 *       marked START arm or backend refusal.
 *     - BEHAVIOUR: marked END retains store and config ownership through
 *       verified completion. After acceptance it finishes locally across
 *       disconnect and serializes other STARTs behind it. The 0x73/0x74
 *       replies report verified commit success
 *       or failure to complete verification.
 *     - BEHAVIOUR: PRELOAD classifies exact sizes. Only 00 4A FF disarms;
 *       disarm with trailing bytes now refuses and leaves the arm intact.
 *       Older firmware can accept a named request as an ordinary arm.
 *
 *   2.12 (2026-12-13)  -- ordinary image store and live drive errors
 *     - ADDITIVE: 0x0085 START reports OD_ERR_DRIVE_RUNTIME (0x0C) for
 *       execution faults before ACK. Live drive DATA and END have terminal
 *       NACKs; after END ACK, [FF][72] reports an execution fault and
 *       only an actual final refresh timeout reports [00][74].
 *     - BEHAVIOUR: live drive 0x07 preflights unsupported escapes, pins
 *       and windows. A live 0x08 START refusal, including contention at
 *       admission, clears the displayed etag. Prefix-only INLINE_LUT
 *       rejection uses 0x04, while failure executing the requested drive
 *       after prefix admission follows the live runtime rules.
 *     - Doc: 0x0047 slot_count. A firmware build may set a slot limit
 *       below OD_FLASH_SLOT_COUNT_MAX; a build that has one must cap
 *       slot_count at it. No wire change: hosts already take the slot
 *       range from slot_count.
 *     - Doc: unclaim keeps stored images. Only factory reset erases the
 *       raw-slot store or deletes the card's /OD files; 0x0057 UNCLAIM
 *       scrubs the secrets and the key and leaves the image store as it
 *       is. Corrects the 2.10 text, which named unclaim beside factory
 *       reset; no firmware erased images on unclaim. A raw-store factory
 *       reset erases every slot; see 2.13 for the full scrub. No wire change.
 *     - BEHAVIOUR: select the lowest qualifying instance for SD and NOR.
 *       Conflicting ties disable SD storage or NOR deep power-down.
 *     - BEHAVIOUR: READ_IDENT byte 2 (proto_minor) now reports the
 *       implemented revision, superseding the 2.8 changelog's use of
 *       OD_PROTOCOL_VERSION_MINOR.
 *     - BEHAVIOUR: raw backends record replay identity, including layout
 *       and map. Pre-2.10 raw slots do not survive migration. See 2.13
 *       for checked mount, migration and identity changes.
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
 *       you know byte 1. See SECTION 4 for the error namespaces.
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
 *       handshake opcodes (0x0054-0x0056), retired 0x0059 and 0x005A.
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
#define OD_PROTOCOL_VERSION_MAJOR      4u
#define OD_PROTOCOL_VERSION_MINOR      2u
#define OD_PROTOCOL_VERSION_STR        "4.2"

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
 *            WiFi passwords and FindMy keys read as 0 (SECTION 4j).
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
 *            0x00 OD_ERR_CONFIG_WRITE_FAILED for checked config admission
 *            refusal on an implementing image store (SECTION 12).
 *            At commit, 0x01 OD_ERR_CONFIG_WRITE_BUSY during any transfer,
 *            store transaction, queued display or refresh (SECTION 4g).
 *            0x02 OD_ERR_CONFIG_READ_ONLY when the config cannot be written
 *            (ManufacturerData.firmware_flags CONFIG_READ_ONLY, SECTION 11.7).
 *            OpenDisplay firmware from 2.9 also refuses (err 0x00) a config
 *            whose 0x02 packet has firmware_flags THIRD_PARTY set.
 * @state:    session required when security enabled. Device computes
 *            expectedChunks = ceil(total / 200).
 *            See SECTION 4g for commit and PRELOAD arm rules.
 *            See SECTION 4j for a config with an empty WiFi password or FindMy
 *            key.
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
 *            [0xFF][0x42][0x00][0x00] OD_ERR_CONFIG_WRITE_FAILED on a
 *            checked config admission refusal at commit (SECTION 12).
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
 *            proto_minor = the implemented 2.x feature level. Meet all applicable
 *                          requirements except those superseded by SECTION 15.
 *                          OD_IDENT_PROTO_MINOR_MAX is the upper bound.
 *                          Never reset it to 0 for spec 3.0 or use this
 *                          byte to detect BLE claim.
 *                          >= OD_STANDARD_PROTO_MINOR (9) also states that the
 *                          display conforms to the standard (SECTION 11);
 *            Level 10 requires all applicable behavior from spec revisions
 *            2.10 through 2.15 as amended by 3.0, including SD and paging,
 *            action and slideshow behavior, live drive error 0x0C, multi-pass
 *            storage, STORE, ordered sources, bindings and action effect 8.
 *            Level 10 alone grants no optional capability (SECTION 11.8).
 *            Level 11 requires the additions of 4.2 that apply to the display:
 *            OD_BUZZER_APPEND, WiFi passwords of up to 61 bytes and the rules
 *            for config secrets (SECTION 4j).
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
#define OD_IDENT_FLAG_CLAIM_MODE       0x20u   /* retired, clear in 4.0 (@since 2.8) */
#define OD_IDENT_FLAG_LEGACY_SECRETS   0x40u   /* as OD_SEC2_SFLAG_LEGACY_SECRETS (@since 2.8) */

/* CMD_READ_IDENT tail: longest board name after board_len. */
#define OD_IDENT_BOARD_MAX             32u

/* CMD_READ_IDENT tail: escapes byte. */
#define OD_IDENT_ESC_WINDOW            0x01u   /* drive-sequence escape 0x0C WINDOW */
#define OD_IDENT_ESC_FILL              0x02u   /* drive-sequence escape 0x0D FILL */

/* --------------------------------------------------------------------------
 * IMAGE STORE + ACTION FAMILY  (0x0047 .. 0x004D)            @since 2.4
 *
 * Two device-local subsystems:
 *   - an IMAGE STORE: numbered slots of panel-ready frames, so an image can
 *     be uploaded once and shown later -- by command (0x004B) or by an
 *     action -- with no host connected. Raw slots in flash (external SPI
 *     NOR, or a partition of the chip's own flash) or (2.10) files on an SD
 *     card; as many slots as fit, up to 240 or the build's lower limit
 *     (2.10; raw slots stopped at 32 before). These commands expose one
 *     store; 0x0047 says which kind. SECTION 13 exposes qualified stores.
 *     Multi-pass image storage (2.13) adds one
 *     independently replayable 2-8 pass full-screen image per upload.
 *     Raw groups use consecutive strides and SD groups use one file.
 *     The head is the display and slideshow address. See SECTIONS 11.8 and 12;
 *   - an ACTION TABLE: config packet 0xB2 (ActionEntryHead/ActionStep in
 *     opendisplay_structs.h), trigger -> effect sequences the device runs
 *     locally. 0x004C/0x004D observe and exercise it.
 * Rules shared by this family:
 *   - FRAMING is [status][echo][data...]. Ordinary application NACKs are
 *     [FF][cmd_lo]. Security and dispatcher gate refusals are normally
 *     three bytes in this family (legacy auth-required can be two).
 *     Apply the applicable gate framing before decoding application replies.
 *   - GATING is the ordinary session gate: with encryption enabled an
 *     unauthenticated caller gets RESP_AUTH_REQUIRED. None is plaintext-exempt.
 *   - A target without the store does not route 0x0047-0x004B.
 *     From Firmware_Unified 3.3.2 unknown commands reply
 *     [FF][cmd_lo]; earlier versions stay silent. Detect the store with
 *     CMD_FLASH_INFO (0x0047).
 *     A build without an action runner may also NACK 0x004C and 0x004D.
 *     Handle session / gate refusals first: store presence is unknown;
 *     authenticate and probe again when admitted. [0x00][0x47] with at
 *     least 10 data bytes means present. Only an admitted bare
 *     [0xFF][0x47] or a timeout means absent.
 *   - ERASE, DISPLAY and PRELOAD slot indices are 0-based
 *     and < slot_count from 0x0047, within 0x00-0xEF. 0xF0-0xFF are reserved
 *     to avoid plaintext session statuses 0xFE and 0xFF. The LIST cursor
 *     and the 0xFF sentinels for ERASE_ALL and PRELOAD disarm are exempt.
 *     ERASE, DISPLAY and PRELOAD arm ACKs are [0x00][cmd_lo][index].
 *     PRELOAD disarm ACK is [0x00][0x4A].
 *     A host also treats legacy ERASE and DISPLAY [0xFF][cmd_lo][index]
 *     refusals as failures. Index 0 is indistinguishable from SEC2 code 0x00.
 *   - The INFO backend byte, LIST cursor, PRELOAD disarm and bare ERASE and
 *     DISPLAY refusals date from 2.10 (2.9 had indexed refusals); the
 *     OWNERSHIP rule below changes none of them.
 *   - OWNERSHIP: on an adopted store (13.5), ERASE and a PRELOAD arm
 *     refuse with RESP_AUTH_REQUIRED, [0x00][cmd_lo][0xFE], unless the
 *     device is UNCLAIMED, or is CLAIMED and the request passed the
 *     session gate (SECTION 10). A store whose mark cannot be read counts
 *     as adopted here. No legacy command erases or programs a raw store's
 *     format sector, which holds its layout and marks, or a card's
 *     /OD/OWNER.ODM.
 *   - DIGEST = CRC-32/ISO-HDLC (zlib.crc32: reflected poly 0xEDB88320, init
 *     and xorout 0xFFFFFFFF) over the slot's complete UNCOMPRESSED payload
 *     (one ordinary frame or all passes of a multi-pass image).
 * Targets with a store: efr32bg22-slc and nordic-zephyr nRF52840 (raw
 * slots in SPI NOR), esp32-idf (raw slots in its own flash, or an SD card).
 *
 * CARD STORE (OD_FLASH_BACKEND_SD_CARD)                           @since 2.10
 * A slot is a file on the card. INFO, LIST and ordinary command shapes
 * match raw storage. See SECTION 12, CARD STORE, for multi-pass image file
 * formats, continuity, deletion, guarded uploads and playback.
 *   - LEGACY SOURCE: the card when the config has an active SD FlashConfig
 *     record (opendisplay_structs.h), else the build's raw-slot store.
 *     The legacy commands use that one source. A configured card that is
 *     missing reads as not mounted. CMD_STORE names a store explicitly
 *     under SECTION 13. Legacy commands and DISPLAY_SLOT keep this
 *     selection when the owner configures a slideshow under SECTION 14.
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
 *   - Ordinary FITS requires ODF1 magic, bytes 4..18 equal to the current
 *     base identity and exact length 24 plus the ordinary frame size.
 *     It reports VALID with the stored digest; verify its CRC at display.
 *     Absence reports FREE. Other files are classified by SECTION 12.
 * -------------------------------------------------------------------------- */

/* --------------------------------------------------------------------------
 * @opcode: 0x0047   @name: CMD_FLASH_INFO   @dir: host->device
 * @request:  [0x00][0x47]  (no payload; extra bytes ignored)
 * @response: [0x00][0x47][mounted:1][slot_count:1][slot_stride:4 LE][capacity:4 LE]
 *            (Fixed data layout: FlashInfoResponse, opendisplay_structs.h)
 *            Accept 12 bytes or more. Byte 12, if present, is the backend
 *            kind (@since 2.10); ignore further bytes.
 *              mounted     = 1 when the store is accessible (including a
 *                            legacy-map read-only mount), 0 otherwise.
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
 *                            4096 using ordinary frame size (an ODF1 file
 *                            is 24 + frame size). capacity = volume size in bytes,
 *                            0xFFFFFFFF if larger. slot_count
 *                            = volume size / slot_stride, at most 240: the
 *                            ADDRESSABLE range. FAT allocation and other
 *                            files can fill the volume first; a START that
 *                            then finds no room is refused
 *                            (OD_ERR_STORE_FAILED).
 *            When mounted = 0, slot_count, slot_stride and capacity are 0
 *            (2.10). LIST, ERASE, DISPLAY and PRELOAD arm requests fail;
 *            PRELOAD disarm is accepted. A per-image staging shortfall
 *            leaves mounted geometry intact.
 * @errors:   none -- always ACKs, including with no flash fitted.
 * @state:    The raw store uses ordinary frame geometry and base identity.
 *            A config commit re-evaluates access under SECTIONS 4g and 12.
 *            A matching v2 layout mounts without erases. Validated v1
 *            migration or a proven geometry change can discard every slot.
 *            An identity or map mismatch can require read-only or offline
 *            access. Card files remain and are checked against current
 *            identity. INFO, LIST, ERASE and DISPLAY leave pending arms
 *            alone under their normal mounted and busy rules.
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
 *            Reject short pages, nonconsecutive indexes and inconsistent
 *            groups across pages. Take capacity for indexing from INFO.
 *            state = FlashSlotState (opendisplay_structs.h): 0xFF FREE,
 *            0xFE WRITING (reusable), 0xFC VALID, 0x00 BAD or 0xF8 MEMBER.
 *            A complete compatible head is VALID with D even during
 *            temporary ineligibility. An incompatible or confirmed-bad
 *            head is BAD. Its validated reserved continuations remain
 *            MEMBER. Ordinary-only and legacy-map raw mounts project
 *            protected multi-pass storage as BAD. An SD ODP2 reservation
 *            is BAD.
 *            Preserve unknown ordinary state bytes; hosts treat them as
 *            occupied and unavailable. A remembered payload failure alone
 *            permits explicit host DISPLAY recheck under SECTION 12.
 *            digest = meaningful for VALID. FREE and MEMBER report zero,
 *            as do BAD entries for multi-pass storage. WRITING reports 0xFFFFFFFF.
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
 *            Writable card: delete the slot file (a FREE slot ACKs) or
 *            all managed files for ERASE_ALL, with verified continuity.
 *            Raw: refuse a validated member by index. Erasing a head
 *            releases matching continuations as reusable WRITING. An
 *            unowned invalid-count ODM1 needs explicit erase. See SECTION 12.
 * @errors:   [0xFF][0x49] on every refusal: empty payload, store not
 *            mounted, invalid slot index, stored upload in progress, or
 *            read-only mount, reserved member or erase/deletion failure.
 *            For legacy refusals, see the image-store family banner.
 *            An adopted store on a claimed device gives
 *            [0x00][0x49][0xFE] without an owner session (family
 *            banner, OWNERSHIP).
 * @timing:   BLOCKING. Raw single-slot ERASE erases the full stride.
 *            From INFO, wait max(10 s, slot_stride/4096 x 0.4 s + 20 s).
 *            Raw FLASH_ERASE_ALL erases and verifies each 4 KiB header
 *            sector in ascending order, stopping at the first failure.
 *            From INFO, wait slot_count x 0.4 s + 20 s (96 s of erase
 *            time at 240 slots, plus 20 s overhead).
 *            Factory reset scrubs and verifies the raw superblock and full
 *            slot area, even when unmounted, under SECTION 12.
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
 * and 0xFF. ERASE_ALL and PRELOAD disarm use 0xFF.
 * A store has as many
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

/* Multi-pass image files on SD (SECTION 12, CARD STORE).
 * Both headers are 40 bytes. */
#define OD_ODF2_MAGIC                  0x3246444Fu
#define OD_ODP2_MAGIC                  0x3250444Fu
#define OD_ODF2_HEADER_SIZE            40u

/* --------------------------------------------------------------------------
 * @opcode: 0x004A   @name: CMD_FLASH_PRELOAD   @dir: host->device
 * @request:  Arm [00][4A][H]; disarm [00][4A][FF].
 * @response: [00][4A][H] for an arm and [00][4A] for disarm.
 * @errors:   [FF][4A] for refusal or a malformed length or shape. Only
 *            the exact three-byte FF form disarms. An arm on an adopted
 *            store of a claimed device gives [00][4A][FE] without an
 *            owner session (family banner, OWNERSHIP). Existing gates precede all checks.
 * @state:    One arm per requesting origin and connection generation.
 *            Reconnecting creates a new generation even on a reused handle.
 *            A successful arm replaces only that owner's arm and neither
 *            reserves nor erases space nor checks temperature. A refused
 *            arm leaves the previous arm intact. An arm diverts a
 *            subsequent Direct or PIPE full START to store the inflated
 *            frame. Disarm succeeds even without an arm or mounted store,
 *            and can test for disarm support.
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
 *            0x0080), after dispatcher and session gates. Defer this order
 *            while an accepted marked END completes locally (0x0085):
 *              1. Classify. Direct is always full-frame. For PIPE, check
 *                 origin, version and flags byte. An origin refusal
 *                 (including LAN) leaves the in-flight transfer alone.
 *                 An unknown version or missing flags byte aborts it
 *                 outside the full-frame order. Classify by bit 1 of
 *                 flags. Partial and unclassified STARTs leave arms alone.
 *              2. Take the arm, if any, whether valid or invalidated.
 *              3. Abort the in-flight transfer, if any. The abort touches
 *                 no arms. Accepted marked END is outside replacement.
 *              4. Validate the rest, including length and unknown flag
 *                 bits. If validation fails, give its normal refusal.
 *              5. If the arm taken was invalidated, refuse with
 *                 OD_ERR_STORE_FAILED and start nothing. For a valid arm,
 *                 first recheck OWNERSHIP in the family banner, also when
 *                 adoption changed after arming; if it refuses, refuse
 *                 with the same error before opening or changing the
 *                 slot. Then open the slot before the START reply and
 *                 refuse with the same error if opening fails. With no
 *                 arm, proceed with the panel START.
 *            An arm taken at step 2 is spent even if START is
 *            refused. At arm and armed full START, protect
 *            multi-pass image heads, reserved continuations and recognizable
 *            invalid ODM1 headers, including damaged continuations.
 *            See SECTION 12.3.
 *            Protect ODF2/ODP2 by magic regardless of compatibility.
 *            Refuse via [FF][4A] at arm or 0A at step 5 of START. Reject
 *            failed lookups. Only applicable explicit ERASE can release
 *            protected space for ordinary use.
 *            Config commit/clear invalidates arms across origins
 *            (SECTION 4g). Disarm and disconnect clear valid and
 *            invalidated arms. A drive START (0x0085) leaves arms intact.
 *            Transfer abort, partial START, unclassified PIPE START and
 *            device-initiated displays leave pending arms intact.
 *            Ordinary stored uploads:
 *              - A START that opens the slot erases its old content,
 *                even if the upload then fails.
 *              - A DATA or END refusal before completion (e.g. a short
 *                stream or inflate error) ends the upload without a commit
 *                or 0x73 / 0x74. Plain Direct DATA clips excess bytes.
 *                For card cleanup, see SECTION 12, CARD STORE.
 *              - After END is accepted, a completion notification reports
 *                the STORE: RESP_DIRECT_WRITE_REFRESH_SUCCESS (0x73) = slot
 *                committed VALID (card store: file written and closed);
 *                RESP_DIRECT_WRITE_REFRESH_TIMEOUT (0x74) = it did not
 *                (the commit failed: a flash, card write or close error). The
 *                slot then reads FREE or WRITING on raw slots. On a card,
 *                see SECTION 12 for cleanup and reuse.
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
 * @errors:   [FF][4B] on refusal, including invalid index or payload,
 *            unmounted store, member, unavailable or incompatible head,
 *            unconfigured display or transfer in progress. This same
 *            refusal can mean bounded identification was posted or
 *            coalesced for an otherwise admissible request. STORE
 *            SLOT_DETAIL availability 5 means pending or failed
 *            identification. It conveys
 *            neither queue admission nor successful scheduling. The host
 *            may retry explicitly on the same link after the five-second
 *            service window. See the family banner for legacy refusals.
 * @state:    One pending display at a time. A newly accepted request
 *            replaces work that has yet to start. A refusal changes neither
 *            pending work nor cursor. Recheck role, D, K, config, medium
 *            continuity and actual binding before service. Temperature,
 *            resources and ownership follow SECTION 12.
 *            A multi-pass image head blocked only by a remembered payload
 *            failure may be queued for explicit host recheck under normal
 *            structure, qualification, policy, resources and ownership
 *            checks. Retire the hint only after successful full
 *            verification, durably if persisted. Failed verification
 *            authorizes neither display nor deletion. Action runners,
 *            including DISPLAY_SLOT, skip this BAD head.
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

/* 0x004E and 0x004F reserved. */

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
 *              [0xFF][0x53][0x02][0x00]  neither battery nor solar; refuses
 *                                        to sleep.
 *              [0xFF][0x53][0x03][0x00]  extended form: bad arguments.
 *              [0xFF][0x53][0x04][0x00]  extended form: PERSIST write failed.
 *              [0xFF][0x53][0x00][0x00]  unsupported target (nRF; may instead
 *                                        stay silent and log).
 *              [0x00][0x53][0xFE]        SEC2 auth required (SECTION 10).
 * @errors:   NACK data[0] scoped to opcode 0x53 (OD_ERR_DEEP_SLEEP_*, see
 *            SECTION 4c): 0x00 UNSUPPORTED, 0x01 DISABLED
 *            (deep_sleep_time_seconds == 0), 0x02 NOT_BATTERY (power_mode
 *            is neither battery nor solar; firmware before 3.6 also refuses
 *            solar), 0x03 BAD_ARGS, 0x04 PERSIST_FAILED. CRITICAL client rule:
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
 * @response: [0x00][0x54][sec_ver:1][state:1][flags:1][wait_s:2 LE][uid:8]
 *              [timeout_s:2 LE][dflags:1][eligibility:1]   (19 bytes)
 *            sec_ver      = OD_SEC2_VERSION;
 *            state        = OD_SEC2_STATE_*;
 *            flags        = OD_SEC2_SFLAG_*;
 *            wait_s       = admission wait in seconds with SFLAG_CLAIM_V2;
 *            uid          = the device identity bound into every transcript;
 *            timeout_s    = lifetime a session opened now gets;
 *            dflags       = OD_SEC2_DFLAG_*;
 *            eligibility  = OD_BLE_CLAIM_REASON_* with SFLAG_CLAIM_V2.
 *            Without it zero and ignore wait_s and eligibility (SECTION 15).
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
 * @request:  Historical [0x00][0x55][sub][frag][chunk...] withdrawn in 3.0
 * @response: No success response.
 * @errors:   [0xFF][0x55][sub][0x11] once per dispatchable BLE value,
 *            including ABORT, EXIT and unknown subcommands.
 *            Echo zero for absent sub. LAN retains WRONG_TRANSPORT.
 * @state:    PLAINTEXT. Reject without parsing, state creation, debit or drawing.
 *            No boot or gesture window. See SECTION 15 for new claims.
 * @targets:  Firmware_Unified with protocol 3.0 or later
 * @since:    2.8
 * -------------------------------------------------------------------------- */
#define CMD_SEC_CLAIM                  0x0055u

/* --------------------------------------------------------------------------
 * @opcode: 0x0056   @name: CMD_SEC_AUTH   @dir: host->device
 * @request:  [0x00][0x56][sub][0x80][body] HELLO 82 B or FINISH 16 B
 * @response: [0x00][0x56][sub][0x80][body] HELLO 81 B or FINISH 18 B
 * @errors:   [0xFF][0x56][sub][err] (SECTION 4h, SECTION 15)
 * @state:    PLAINTEXT, BLE only. Ordinary owner login or installation on
 *            the reserved link. Whole values only. See SECTION 15.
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
 *            images. Firmware_Unified docs/SECURITY_V3.md section 11.
 * @targets:  Firmware_Unified 3.x (all targets)
 * @since:    2.8
 * -------------------------------------------------------------------------- */
#define CMD_SEC_KEY                    0x0057u

/* --------------------------------------------------------------------------
 * @opcode: 0x0058   @name: CMD_STORE   @dir: host->device
 * @request:  [00][58][sub][body] of the exact shape in SECTION 13 or 14.
 * @response: [00][58][sub][body] of the exact shape in SECTION 13 or 14.
 * @errors:   [FF][58][OD_ERR_STORE_*][sub]; sub=00 if absent. Decode generic
 *            dispatcher and record gate replies before application replies.
 *            A bare [FF][58] or no reply gives no extension capability.
 * @state:    SECTION 13 defines discovery, authorization and media binding.
 * @limits:   Use one frame. Page sizing and BLE MTUs are in SECTION 13.
 * @targets:  Optional; no implementation implied by the canonical header.
 * @since:    2.14
 * -------------------------------------------------------------------------- */
#define CMD_STORE                      0x0058u

/* --------------------------------------------------------------------------
 * @opcode: 0x0059   @name: CMD_BLE_CLAIM   @dir: host->device
 * @request:  Withdrawn. Permanently reserved for claim v1.
 * @response: No success response.
 * @errors:   [0xFF][0x59][sub][0x11] on BLE, error 0x0F otherwise.
 * @state:    PLAINTEXT. Echo zero if absent. See SECTION 15.
 * @targets:  Firmware_Unified
 * @since:    3.0
 * -------------------------------------------------------------------------- */
#define CMD_BLE_CLAIM                  0x0059u

/* --------------------------------------------------------------------------
 * @opcode: 0x005A   @name: CMD_BLE_CLAIM_V2   @dir: host->device
 * @request:  [0x00][0x5A][sub][0x80][body] START or SUBMIT
 * @response: [0x00][0x5A][sub][0x80][body] READY or PROOF
 * @errors:   Same prefix with REFUSED, MISMATCH or ERROR (SECTION 15).
 * @state:    PLAINTEXT even inside a session. Direct BLE only.
 * @targets:  Firmware_Unified (disabled builds refuse START)
 * @since:    4.0
 * -------------------------------------------------------------------------- */
#define CMD_BLE_CLAIM_V2               0x005Au

/* SEC2 shared values (Firmware_Unified docs/SECURITY_V3.md sections 3-11). */
#define OD_SEC2_VERSION                0x02u   /* sec_ver in SEC_STATUS; ver in HELLO */
#define OD_SEC2_STATUS_LEN             19u     /* SEC_STATUS response, whole frame */
#define OD_SEC2_WHOLE_VALUE            0x80u   /* exact fourth byte */
#define OD_SEC2_AUTH_WRITE_MIN         86u
#define OD_SEC2_AUTH_NOTIFY_MIN        85u
#define OD_SEC2_AUTH_MTU_MIN           89u
#define OD_SEC2_AUTH_CEILING_MIN       85u
#define OD_SEC2_AUTH_CEILING_MAX       244u

/* SEC_STATUS state byte. */
#define OD_SEC2_STATE_UNCLAIMED        0u
#define OD_SEC2_STATE_CLAIM_PENDING    1u      /* reserved, never emitted */
#define OD_SEC2_STATE_CLAIMED          2u
#define OD_SEC2_STATE_LOCKED           3u      /* check eligibility before interpreting LOCKED */

/* SEC_STATUS flags byte. */
#define OD_SEC2_SFLAG_CLAIM_MODE       0x01u   /* retired, clear in 4.0 */
#define OD_SEC2_SFLAG_SESSION_ACTIVE   0x02u   /* on this connection */
#define OD_SEC2_SFLAG_RESET_PENDING    0x04u
#define OD_SEC2_SFLAG_LEGACY_SECRETS   0x08u   /* unclaimed, stored config holds 2.x secrets */
#define OD_SEC2_SFLAG_ROTATION_SUGGESTED 0x10u /* key migrated from 2.x */
#define OD_SEC2_SFLAG_CLAIM_MODE_FRESH 0x20u   /* retired, clear in 4.0 */
#define OD_SEC2_SFLAG_CONFIG_LOCKED    0x40u
#define OD_SEC2_SFLAG_CLAIM_V2         0x80u

/* dflags: device capability byte, in SEC_STATUS and every transcript. */
#define OD_SEC2_DFLAG_HAS_PANEL        0x01u
#define OD_SEC2_DFLAG_HAS_RESET_PIN    0x02u
#define OD_SEC2_DFLAG_KEY_LEGACY       0x04u   /* key migrated from 2.x; always 0 in a claim */
#define OD_SEC2_DFLAG_CLAIM_MODE_FRESH 0x08u   /* retired, clear in 4.0 */
#define OD_SEC2_DFLAG_INSTALL          0x10u   /* provisional HELLO reply only */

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
 *            4i. OD_ERR_STORE_FAILED (0x0A) means a spent invalidated arm
 *            or an unavailable destination (see the order in 0x004A).
 * @state:    Begins a full-frame image session. Follow the START decision
 *            order in 0x004A and the local completion ordering in 0x0085.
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
 *            A live drive failure during DATA ends the session with
 *            [FF][71], including a missing or rejected later-pass LUT.
 * @state:    Continues an accepted 0x70, 0x76 or 0x85 session. For marked
 *            0x85 each DATA must be nonempty and is ACKed exactly [00][71].
 *            Refuse excess, overflow, invalid zlib input and nonsequential
 *            internal writes. Never clip DATA for a STORE_ONLY transfer.
 *            See 0x0085 for owner and deadline rules.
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
 *            via 0x0076 partial, 0x0080 PIPE and live 0x0085 drive.
 *            For an ordinary stored upload, 0x73 / 0x74 report the slot
 *            commit (0x004A). For marked 0x0085, 0x73 means verified storage
 *            and 0x74 means verified storage did not complete (0x0085).
 * @errors:   [FF][72] for incomplete input (missing bytes / zlib flush)
 *            or failure to start completion after ACK. For live drive END,
 *            only an actual final refresh timeout after ACK reports [00][74].
 *            Other drive END faults, including after ACK, use [FF][72].
 *            [00][73] means the whole live drive write completed. The 0C
 *            runtime error byte is exclusive to the 0x85 START reply.
 *            A Direct 0x70 session keeps its own response rules.
 * @state:    Finalizes an accepted 0x70, 0x76 or 0x85 session.
 *            Marked 0x85 requires exactly [00][72] or [00][72][00],
 *            with exact complete input and no etag tail. Its owner,
 *            acceptance and verified completion rules are in 0x0085.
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
 *            must equal the currently displayed etag. Defer admission
 *            while an accepted marked END completes locally (0x0085).
 * @limits:   START plaintext <= 200 bytes.
 * @targets:  Firmware | NRF54      (NOT Silabs, NOT NRF52811)
 * -------------------------------------------------------------------------- */
#define CMD_PARTIAL_WRITE_START        0x0076u

/* --------------------------------------------------------------------------
 * @opcode: 0x0077   @name: CMD_BUZZER   @dir: host->device
 * @request:  [0x00][0x77][buzzer_instance:1][outer_repeats:1][n_patterns:1][patterns...]
 *            buzzer_instance: bits 0-6 the buzzer, bit 7 OD_BUZZER_APPEND.
 *              Bit clear: the melody starts at once. It replaces the melody
 *              that plays and the one that waits.
 *              Bit set (@since 4.2): the melody starts when the one that
 *              plays ends, without a gap, or at once when none plays. One
 *              melody can wait.
 * @response: [0x00][0x77] (RESP_BUZZER_ACK).
 * @errors:   [0xFF][0x77][err:1][0x00]. What plays and what waits stays:
 *              0x01 body too short, 0x02 no such buzzer,
 *              0x03 buzzer without a drive pin, 0x04 no patterns,
 *              0x05 truncated or too long, 0x06 trailing bytes,
 *              0x07 OD_ERR_BUZZER_QUEUE_FULL: a melody waits already. Send
 *                   the frame again when the melody that plays has ended.
 *            A display without OD_BUZZER_APPEND answers 0x02 to a frame that
 *            has the bit set (see 11.8).
 * @state:    session required when security enabled.
 * @limits:   -
 * @targets:  Firmware | NRF54      (NOT Silabs, NOT NRF52811)
 * -------------------------------------------------------------------------- */
#define CMD_BUZZER                     0x0077u
#define OD_BUZZER_APPEND               0x80u   /* bit 7 of buzzer_instance (@since 4.2) */
#define OD_ERR_BUZZER_QUEUE_FULL       0x07u   /* scoped to 0x0077 (@since 4.2) */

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
 *              0x0A OD_ERR_STORE_FAILED (full: invalidated arm or
 *                   destination unavailable for ordinary use; see 0x004A,
 *                   @since 2.10).
 *            (0x04 unused.) See SECTION 4; do NOT emit OD_ERR_PARTIAL_* here --
 *            0x03/0x05/0x06/0x07 mean different things in the two namespaces.
 * @state:    For full-frame START, follow the 0x004A decision order.
 *            After dispatcher and session gates, origin refusal
 *            preserves an in-flight transfer. Other PIPE STARTs abort it,
 *            including one with an unknown version or a missing flags
 *            byte. Defer START admission until any accepted marked END
 *            completes locally (0x0085). A new session starts with seq = 0.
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
 *            OPEN first aborts any in-flight direct-write transfer (they
 *            share one panel object). Defer OPEN admission while an accepted
 *            marked END completes locally (0x0085). A BLE disconnect
 *            force-closes the raw session, so a dropped link cannot leave
 *            the rail powered or the panel driving.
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
 * @request:  LIVE (STORE_ONLY clear):
 *            [0x00][0x85][mode:1][refresh:1][flags:1][rsv:2]
 *              [old_etag:4 BE]            present IFF flags bit3 ETAG (2.5)
 *              [x:2][y:2][w:2][h:2] LE    present IFF flags bit4 RECT (2.6)
 *              [uncompressed_size:4 LE]   present IFF flags bit0 COMPRESSED
 *              [first data bytes...]
 *            STORE_ONLY (2.13): never a frame of its own. It travels in
 *              STORE WRITE_START (SECTION 13.3) as start_cmd 00 85 and
 *              start_body [M][00][flags][H][P][T:4 LE if compressed]
 *              [D:4 LE].
 *            Exactly flags 20 (9-byte body) or 21 (13 bytes); refresh 0,
 *            no other flags and no inline pixels. D is mandatory even
 *            when zero and covers the complete uncompressed payload.
 *            For 21 require T = computed total and advertised
 *            OD_TRANSMISSION_MODE_STREAMING_DECOMPRESSION
 *            (0x20 transmission_modes bit 0). Select plain
 *            when compression is unavailable. DATA carries
 *            exactly one RFC 1950 zlib DEFLATE stream (CINFO <= 1, FDICT
 *            clear, FCHECK and Adler-32 valid, no trailing bytes).
 * @response: LIVE: [00][85][mode][passes][temp_c] on accept.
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
 *            STORE_ONLY: start_ack_body exactly [M][P][7F] inside the
 *            WRITE_START ACK [00][58][08][R][slot][00 85][M][P][7F]. 7F
 *            means temperature was not sampled. Wait for this exact ACK.
 * @errors:   [FF][85][err][mode] for a standalone 0x0085 request. See
 *            SECTION 4e for the echoed mode and unchanged gate and
 *            malformed-frame precedence. STORE_ONLY never emits 06, 09 or
 *            0C. A STORE_ONLY body inside WRITE_START is refused with STORE
 *            reply framing [FF][58][error][08] (13.2, 13.3), never an 85
 *            frame.
 *
 * @doc: Live writes and multi-pass image storage select a config-declared
 *       drive mode. The following live upload rules apply with STORE_ONLY clear.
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
 *                          An accepted live 0x0085 clears the displayed etag; set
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
 *         bit5 STORE_ONLY  multi-pass image storage. Route before the live
 *                          reserved mask. A parser without STORE_ONLY
 *                          support rejects bit 5 with 01 BAD_ARGS under the
 *                          reserved mask, before live dispatch. Legacy
 *                          parsers from 2.5 refused this reserved bit.
 *                          Pre-2.5 parsers can ignore it and draw the tail
 *                          as pixels. Never use
 *                          marked START as discovery; see 11.8.
 *         bits6-7 reserved, must be 0.
 * @rsv:   Live: 2 bytes, zero unless INLINE_LUT. Marked: H and P.
 * @state: Live START that takes ownership aborts any in-flight transfer.
 *         Accepted marked END finishes locally before START admission.
 *         DATA and END use 0x0071 and 0x0072.
 *         Preflight the requested sequence before execution. 07 means
 *         the unsupported escape, pin or window caused refusal before
 *         sending any step of that sequence. Separate panel power-up,
 *         a binding probe or the sleep sequence may still do I/O.
 *         See SECTION 4e for the LUT and runtime failure rules.
 *         A live runtime fault terminates the transfer and clears the
 *         displayed etag. Earlier changes may be visible. Stop sending
 *         this transfer and discard cached prior image identity. Recover
 *         with an unclaimed full frame. Failed transfers never commit
 *         END's new etag or send refresh success.
 *
 *         Route marked START before changing live state, taking a fresh
 *         panel binding or descriptor, replacing/aborting a transfer or
 *         powering the panel. Unsupported marked START changes no active
 *         transfer or displayed etag, even with malformed H or P.
 *         A marked START outside STORE WRITE_START (SECTION 13.3)
 *         refuses with 0B. A short header follows normal malformed-frame
 *         precedence. At the busy check, an active transfer from any
 *         owner or origin causes STORE BUSY [FF][58][07][08] (13.3).
 *         Leave that transfer, any unrelated work and displayed etag
 *         intact. Revalidate mode, binding, resources and destination
 *         before mutation.
 *         Prepare and verify only the raw head stride before ACK. For SD,
 *         reserve and verify a new file or verify a matching restart under
 *         continuity before ACK. Hold the whole destination until complete.
 *         Restart writes a complete new stream from payload offset zero.
 *         Never unlink, partially resume or automatically replace a
 *         committed SD image. See SECTION 12 for backend rules.
 *
 *         Marked DATA and END use Direct for T uncompressed bytes. Inflate
 *         once and append in order, with no offset on the wire. A wrong
 *         owner refusal leaves the transfer alone. Admitted owner DATA
 *         or END error before acceptance aborts without publication or
 *         completion. END acceptance is one serialized transition after
 *         exact input validation, successful enqueue of [00][72] to the
 *         original owner and release of the pre-commit transport barrier.
 *         Disconnect, failed enqueue, timeout or barrier abort before
 *         acceptance prevents publication. Bound the device's wait for the
 *         next owner DATA or END using the target's Direct inactivity
 *         policy where implemented. Expiry aborts and releases ownership
 *         without publication. Processing an admitted command within its
 *         ACK budget does not count as inactivity. An ACK seen before a later
 *         barrier failure is inconclusive.
 *
 *         Acceptance ends the abortable transfer and starts local
 *         completion. Finish once, holding exclusive store and config
 *         ownership. A disconnect, transfer abort, duplicate DATA/END or
 *         attempted replacement from any origin cannot cancel it. Send the
 *         completion only to the still-current owner. Serialize Direct,
 *         partial, PIPE and drive START, and SPI RAW OPEN, behind local
 *         completion. Use normal command queuing and existing dispatcher
 *         gates and busy rules where applicable. For queued commands,
 *         recheck the requesting link/session and apply normal command
 *         admission only after local completion releases ownership.
 *         Compare the CRC of exactly T inflated bytes with START D before
 *         publication. A mismatch after ACK reports [00][74], leaving the
 *         raw head FREE or SD reservation unfinished. Check payload before
 *         raw publication and again after head program. For SD verify
 *         committed bytes through a fresh reader after writer close with
 *         continuity and cache invalidation (SECTION 12). Only verified
 *         storage of START D warrants [00][73]. [00][74] can leave a
 *         reservation or published file whose final verification failed.
 *         Late [FF][72], [00][74] or missing completion is failure or
 *         uncertain outcome. Rediscover with STORE INFO and SLOT_DETAIL;
 *         metadata alone cannot confirm the attempt or current payload
 *         integrity.
 *         No marked transfer step refreshes or changes displayed etag.
 *         Replacing stored content invalidates its cursor identity.
 *
 *         Client sequence for multi-pass image storage:
 *           - Discover under 11.8, read exact CONFIG_READ, and use ordered
 *             delivery and one serialized owner. Keep the same connection
 *             and secure session through commit, without transparent
 *             renewal. Render top-level M, check bounds and compression,
 *             compute D and prepare all bytes before WRITE_START.
 *             Deduplication requires role, index, M/P/S, D and compatible
 *             K; an unresolved binding or D alone cannot prove identity.
 *           - Send one marked START inside STORE WRITE_START (13.3).
 *             After an ambiguous START, abort and retire the link.
 *             Any explicit retry starts with discovery, fresh config,
 *             rendering and WRITE_START. Transports that replay requests across
 *             generations need a separate contract.
 *           - Verify each exact DATA, END and completion reply. After 73
 *             require fresh SLOT_DETAIL with VALID role-1 H/M/P/S/D match
 *             before reporting verified commit. Temporary ineligibility
 *             does not change this test. No automatic retry, fallback,
 *             rollback, display or erase after ambiguity or failure.
 *             DISPLAY ACK reports queue acceptance only.
 * @timing: A live pass boundary can refresh on START or any DATA chunk;
 *          budget ACK waits for the slowest requested pass.
 *          Multi-pass image storage waits (seconds):
 *            START: max(10, slot_stride / 4096 x 0.4 + 20) from INFO,
 *                   covering head erase/verify or full SD reservation,
 *                   sync and verification or restart verification.
 *            Each DATA and END ACK: 90, including deferred stride erases
 *                   and writes triggered by a single chunk or final inflate.
 *            Completion after END ACK: 130, including readback/publication.
 *          These are host wait budgets. Check resources, worst-case
 *          operation time and session lifetime at START before
 *          mutation. The same START wait applies to raw,
 *          SD creation and SD restart. Include the entire SD reservation,
 *          sync and readback or restart check. For each DATA and END ACK,
 *          bound every deferred stride erase that one chunk or final
 *          inflate output can trigger, plus writes and inflate work.
 *          A compressed chunk can reach multiple or all later strides.
 *          Refuse if any deadline cannot be met: marked START backend
 *          refusal 0B. A 47-sector stride gives a
 *          38.8 s START allowance. The other 94 sectors in a three-pass
 *          run can use 37.6 s of one ACK budget.
 *          Losing a START ACK can cost the replaced image.
 * @targets:  Unified (esp32-idf, nordic-zephyr, efr32bg22-slc) | Silabs
 * @since:    2.3 (DRIVER_MIGRATION.md Rev 2)
 * -------------------------------------------------------------------------- */
#define CMD_DRIVE_WRITE_START          0x0085u

/* CMD_DRIVE_WRITE_START flags (request byte 4). */
#define DRIVE_WRITE_FLAG_COMPRESSED    0x01u
#define DRIVE_WRITE_FLAG_PIPELINED     0x02u   /* refused on Unified */
#define DRIVE_WRITE_FLAG_ETAG          0x08u   /* old_etag:4 BE after the header (2.5) */
#define DRIVE_WRITE_FLAG_RECT          0x10u   /* x,y,w,h:2 LE each after old_etag (2.6) */
#define DRIVE_WRITE_FLAG_STORE_ONLY    0x20u   /* multi-pass image storage (2.13) */
#define DRIVE_WRITE_FLAG_RESERVED      0xE0u   /* live parser rejection mask; route STORE_ONLY first */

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
/* 0x4E and 0x4F reserved. */
#define RESP_AUTHENTICATE              0x50u
#define RESP_ENTER_DFU                 0x51u
#define RESP_POWER_OFF                 0x52u
#define RESP_DEEP_SLEEP                0x53u
#define RESP_STORE                     0x58u

/* Direct-write family (Firmware / NRF52811 + shared). The completion
 * notifications also apply to PIPE. Interpret them by START disposition:
 * live panel, ordinary slot (0x004A) or verified multi-pass image
 * storage (0x0085). */
#define RESP_DIRECT_WRITE_START_ACK        0x70u
#define RESP_DIRECT_WRITE_DATA_ACK         0x71u
#define RESP_DIRECT_WRITE_END_ACK          0x72u
/* Live panel write, ordinary slot commit or verified multi-pass image
 * storage succeeded. */
#define RESP_DIRECT_WRITE_REFRESH_SUCCESS  0x73u
/* Panel refresh timed out, ordinary commit failed or multi-pass image
 * storage was not verified. */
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
 *   START selects live refresh, ordinary commit or verified multi-pass commit.
 *   Distinguish by command context. Do not send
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
#define OD_ERR_DEEP_SLEEP_NOT_BATTERY  0x02u   /* power_mode is neither battery nor solar (before 3.6: not battery) */
#define OD_ERR_DEEP_SLEEP_BAD_ARGS     0x03u   /* extended form: range, reserved flag, PERSIST > 65535 */
#define OD_ERR_DEEP_SLEEP_PERSIST_FAILED 0x04u /* extended form: stored-config write failed */

/* --------------------------------------------------------------------------
 * 4d. POWER-OFF errors -- scope: CMD_POWER_OFF (0x0052) ONLY.
 *     NACK frame: [0xFF][0x52][err][0x00].
 * -------------------------------------------------------------------------- */
#define OD_ERR_POWER_OFF_UNSUPPORTED   0x00u   /* no D-FF power latch on this target */

/* --------------------------------------------------------------------------
 * 4e. DRIVE-WRITE errors -- scope: CMD_DRIVE_WRITE_START (0x0085) ONLY.
 *     NACK frame: [FF][85][err][mode]. Marked START and errors 0B/0C
 *     echo the requested mode, with zero if unavailable. Other live
 *     refusals echo the request except TEMP_RANGE, which names the
 *     substituted mode when substitution is refused for stream sizing.
 *     A short live header may report mode zero. 0A belongs to SECTION 4i.
 *
 *     Live START: preflight the requested drive sequence. On 07 send no
 *     step of the refused sequence (unsupported escape, pin or window).
 *     Separate power-up, binding probe and sleep I/O remain possible.
 *     Use 02 for LUT resolution failure before pass 0 executes (e.g. a
 *     short or unreadable LUT header). Refusal by the existing pass-0
 *     family lint (missing slot, CRC or lint rejection) uses 07. Keep
 *     existing validation timing: a panel without a LUT family check can
 *     first fail a missing slot at the executing LUT step, which uses 0C.
 *     04 covers invalid stream size/malformed compressed input and,
 *     where supported, INLINE_LUT prefix rejection before pass 0: malformed
 *     or truncated table, CRC/lint rejection or cache admission failure.
 *
 *     Use 08 for BUSY timeout during pass-0 bring-up before its first
 *     image marker, or START admission on a target unable to preempt a
 *     panel user. A live START refusal with 08 clears displayed etag;
 *     retry with an unclaimed full frame once available.
 *     Use 0C if drive execution aborts before START ACK after any
 *     requested pass has attempted its first reset or other panel
 *     operation. Examples include a validated escape failing in use, a
 *     short sequence or LUT read, stale config during execution or a bus
 *     fault. A BUSY timeout during an intermediate refresh reached in
 *     START (even for pass 0), or a missing/rejected LUT for a later pass
 *     reached during START uses 0C. The pass-0 bring-up exception above
 *     still applies. Argument, config and temperature refusals, stale
 *     ETAG and THE ASK retain their meanings and order.
 *
 *     Marked START: 01 syntax, 02 missing/unusable config, 03 bad mode,
 *     04 P or T mismatch, 05 excluded/unqualified mode or unsupported
 *     compression, 07 unusable sequence or marker budget, 08 busy
 *     admission, 0B outside STORE WRITE_START or backend refusal.
 *     06, 09 and 0C are live-only.
 * -------------------------------------------------------------------------- */
#define OD_ERR_DRIVE_BAD_ARGS          0x01u   /* invalid syntax or reserved fields */
#define OD_ERR_DRIVE_NO_CONFIG         0x02u   /* no display, or no drive data */
#define OD_ERR_DRIVE_BAD_MODE          0x03u   /* mode_index not in config */
#define OD_ERR_DRIVE_BAD_SIZE          0x04u   /* size or stream/prefix refusal at START */
#define OD_ERR_DRIVE_UNSUPPORTED       0x05u   /* e.g. PIPELINED on this target */
#define OD_ERR_DRIVE_TEMP_RANGE        0x06u   /* temp outside mode range, temp_policy = REJECT */
/* START preflight refused a sequence before sending any of its steps. */
#define OD_ERR_DRIVE_SEQ_UNSUPPORTED   0x07u
#define OD_ERR_DRIVE_PANEL_BUSY        0x08u   /* admission or live pass-0 bring-up */
#define OD_ERR_DRIVE_ETAG_MISMATCH     0x09u   /* flags ETAG: old_etag != the displayed
                                                * etag; the panel was not touched and the
                                                * displayed etag is now 0 -- send a full
                                                * frame (2.5). On a MATCHING claim: a
                                                * built-in controller lost its record of
                                                * the glass and asks for it, etag kept --
                                                * see 0x0085 THE ASK (2.6) */
/* Marked START refused: outside STORE WRITE_START, or backend refusal.
 * @since 2.13 */
#define OD_ERR_DRIVE_STORE_REFUSED     0x0Bu
/* Terminal live drive execution fault before START ACK. @since 2.12 */
#define OD_ERR_DRIVE_RUNTIME           0x0Cu

/* --------------------------------------------------------------------------
 * 4i. UPLOAD-START errors -- scope: the START of CMD_DIRECT_WRITE_START
 *     (0x0070), CMD_PARTIAL_WRITE (0x0076) and PIPE (0x0080). The byte goes
 *     where each START's NACK puts its error: [0xFF][0x70][err][0x00],
 *     [0xFF][0x76][err][0x00] (4a namespace), [0xFF][0x80][err][0x00]
 *     (4b). Codes 0x08 and 0x09 belong to this START namespace. Code 0x0A
 *     applies only to 0x0070 and classified full PIPE 0x0080 STARTs
 *     under the 0x004A decision order. Partial writes (0x0076 or partial PIPE 0x0080)
 *     and drive writes (0x0085) never emit 0x0A.
 * -------------------------------------------------------------------------- */
#define OD_ERR_NEEDS_MIGRATION         0x08u   /* config has no drive packets for the
                                                * display (or mode 0 breaks the mode-0
                                                * rule): write a config with drive data */
#define OD_ERR_PANEL_BUSY              0x09u   /* the panel stayed BUSY while the upload
                                                * brought it up; transient, retry. Not
                                                * sent by PIPE, which ACKs before the
                                                * panel comes up */
/* Full-frame START spent an invalidated arm or could not use the
 * destination. The host stops. @since 2.10 */
#define OD_ERR_STORE_FAILED            0x0Au

/* --------------------------------------------------------------------------
 * 4g. CONFIG-WRITE errors and commit rules -- scope: CMD_CONFIG_WRITE
 *     (0x0041), CMD_CONFIG_CHUNK (0x0042) and CMD_CONFIG_CLEAR (0x0045).
 *     NACK frame: [0xFF][0x41|0x42|0x45][err][0x00] where specified.
 *     BUSY is checked at commit (single 0x0041, final 0x0042 or 0x0045).
 *     Refuse with OD_ERR_CONFIG_WRITE_BUSY while a Direct, partial, PIPE
 *     or drive transfer or store transaction (including ERASE, marked
 *     upload through verified completion, or recovery) is in progress,
 *     while a display is queued or a refresh runs, or while a display
 *     pass reads the stored config.
 *     A boot screen that has not started is not a queued display: it
 *     reads the config when it draws. A device may still answer BUSY for
 *     it, but only if the boot screen can draw while the connection
 *     stays open.
 *     An upload's refresh or store transaction ends no later than
 *     its completion reply. Staging chunks are exempt from BUSY.
 *     On an implementing image store validate candidate config coverage
 *     at commit under SECTION 12, CONFIG ADMISSION. Validate supported
 *     storage bindings under SECTION 14.2 as part of the same commit.
 *     Refusal uses OD_ERR_CONFIG_WRITE_FAILED [FF][41|42][00][00]. A
 *     refused commit ends the chunked write and preserves committed config
 *     and arms.
 *     The host retries from 0x0041. CONFIG_CLEAR has no candidate
 *     generation to check. It follows the existing clear gates and
 *     BUSY rules. Apply checked mount rules before a destructive remount.
 *     A committed 0x0041, final 0x0042 or successful 0x0045 invalidates
 *     pending PRELOAD arms across all origins and regardless of reply
 *     delivery. Serialize BUSY and
 *     config commit/clear against PRELOAD, START, store transactions
 *     through completion and display work.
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
 * 4j. CONFIG SECRETS -- scope: CMD_CONFIG_READ (0x0040), CMD_CONFIG_WRITE
 *     (0x0041) and CMD_CONFIG_CHUNK (0x0042) of a display whose READ_IDENT
 *     proto_minor is at least OD_CONFIG_SECRETS_PROTO_MINOR. @since 4.2
 *     The secrets are password with password_ext (0x26), and eik,
 *     net_a_adv_key and advertisement_key (0x2D), in every instance. The key
 *     in 0x27 has rules of its own.
 *
 *     READING. The display never returns a secret: not to an owner, not on
 *     the LAN. Its bytes read as 0. What is stored stays visible:
 *       0x26 password_ext[0] = OD_WIFI_PASSWORD_SET
 *       0x2D keys_set        = OD_FINDMY_KEY_* bits
 *     The config CRC matches the bytes as they are returned. A backup made
 *     from a CONFIG_READ holds no secrets.
 *
 *     WRITING. A secret that is not empty replaces the stored one. An empty
 *     one (all 0) keeps it, so a host can write back what it read, or change
 *     one field of it:
 *       password        kept when ssid and encryption_type are those of the
 *                       stored network. For another network the empty password
 *                       counts: it belongs to an open network. A name of 32
 *                       bytes and the same name cut to 31 are one network,
 *                       because hosts have cut it.
 *       eik and advertisement_key
 *                       one pair. Kept when both are empty. If one of them is
 *                       set, both are replaced: an empty other one counts.
 *       net_a_adv_key   kept when empty.
 *     The enable flags of 0x2D do not matter: a tracker that is switched off
 *     keeps its keys. A kept secret is not a new one: it needs no claim.
 *     password_ext counts only behind a full password, whose last byte is not
 *     0, and not when it starts with OD_WIFI_PASSWORD_SET. A display stores it
 *     as 0 otherwise, and keys_set always.
 *
 *     DELETING. Leave the packet out, write another ssid or encryption_type
 *     with an empty password, clear the config, or unclaim the display. One
 *     FindMy key alone cannot be deleted; its enable flag switches it off.
 *
 *     Below this level a display returns the secrets, an empty one in a write
 *     deletes the stored one, and it reads only 32 bytes of a password. A host
 *     MUST NOT write a longer password there.
 * -------------------------------------------------------------------------- */
#define OD_CONFIG_SECRETS_PROTO_MINOR  11u

/* --------------------------------------------------------------------------
 * 4h. SEC2 errors -- scope: CMD_SEC_STATUS..CMD_SEC_KEY (0x0054-0x0057), one
 *     namespace for all four.  NACK frame: [0xFF][cmd_lo][sub][err], always
 *     plaintext for 0x0054-0x0056, sealed for 0x0057.  sub = the request's
 *     sub byte, 0x00 when it was too short to carry one.
 * -------------------------------------------------------------------------- */
#define OD_SEC_ERR_MALFORMED           0x01u   /* length, fragment, version or sub */
#define OD_SEC_ERR_BAD_STATE           0x02u   /* message out of order: restart */
#define OD_SEC_ERR_RATE_LIMITED        0x03u   /* too many handshake starts: wait 60 s */
#define OD_SEC_ERR_NOT_IN_CLAIM_MODE   0x04u   /* legacy claim only */
#define OD_SEC_ERR_ALREADY_CLAIMED     0x05u   /* has a key: use SEC_AUTH */
#define OD_SEC_ERR_NOT_CLAIMED         0x06u   /* SEC_AUTH / SEC_KEY without a key */
#define OD_SEC_ERR_AUTH_FAILED         0x07u   /* proof or confirmation tag mismatch */
#define OD_SEC_ERR_EXPIRED             0x08u   /* step after its timeout: restart */
#define OD_SEC_ERR_BAD_POINT           0x09u   /* peer public key failed validation */
#define OD_SEC_ERR_CRYPTO_ERROR        0x0Au   /* device engine failure (RNG, ECC) */
#define OD_SEC_ERR_STORAGE_ERROR       0x0Bu   /* previous state kept except installation (SECTION 15) */
#define OD_SEC_ERR_BUSY                0x0Cu   /* another long operation: retry */
#define OD_SEC_ERR_ATTEMPTS_EXHAUSTED  0x0Du   /* legacy claim only */
#define OD_SEC_ERR_LOCKED              0x0Eu   /* key unreadable: factory reset */
#define OD_SEC_ERR_WRONG_TRANSPORT     0x0Fu   /* SEC_CLAIM / AUTH / KEY over LAN */
#define OD_SEC_ERR_ACCEPT_PENDING      0x10u   /* reserved for legacy physical acceptance */
#define OD_SEC_ERR_UNSUPPORTED         0x11u   /* retired claim or unsupported AUTH link */

/* --------------------------------------------------------------------------
 * 4f. RAW-SPI errors -- scope: CMD_SPI_RAW (0x0084) ONLY.
 *     NACK frame: [0xFF][0x84][err][sub]  (4th byte echoes the sub-opcode).
 * -------------------------------------------------------------------------- */
#define OD_ERR_SPI_RAW_BAD_ARGS        0x01u   /* missing/short args */
#define OD_ERR_SPI_RAW_NOT_OPEN        0x02u   /* CMD/DATA/BUSY/RESET without OPEN */
#define OD_ERR_SPI_RAW_NO_CONFIG       0x03u   /* no display configured */
#define OD_ERR_SPI_RAW_PANEL           0x04u   /* panel bring-up / bad panel type */
#define OD_ERR_SPI_RAW_UNKNOWN_SUB     0x05u

/* 4j. Qualified image-store errors -- scope: CMD_STORE (0x0058) ONLY. */
#define OD_ERR_STORE_MALFORMED          0x01u /* bad length, field, or shape */
#define OD_ERR_STORE_UNSUPPORTED        0x02u /* unknown subcommand or unsupported option */
#define OD_ERR_STORE_UNKNOWN_STORE      0x03u /* unknown configured ID */
#define OD_ERR_STORE_UNAVAILABLE        0x04u /* medium or operation temporarily unavailable */
#define OD_ERR_STORE_STALE              0x05u /* reference expired or changed */
#define OD_ERR_STORE_FORBIDDEN          0x06u /* requester not authorized or policy refusal */
#define OD_ERR_STORE_BUSY               0x07u /* conflicting ownership or work */
#define OD_ERR_STORE_CONFLICT           0x08u /* destination state or guard mismatch */
#define OD_ERR_STORE_CAPACITY           0x09u /* insufficient image or ownership mark capacity */
#define OD_ERR_STORE_IO                 0x0Au /* I/O, verification or persistence failed */
/* 0x0B reserved. */
#define OD_ERR_STORE_CONFIRMATION       0x0Cu /* initialization offer absent or invalid */
#define OD_ERR_STORE_MTU                0x0Du /* request or required reply cannot fit */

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
 * READ_IDENT, retired BLE_CLAIM and BLE_CLAIM_V2 (SECTION 15).
 * On a claimed device every other opcode without a live session gets
 * [0x00][cmd_lo][0xFE]. On a claimed
 * device, plaintext LAN answers SESSION_REQUIRED; LAN uses TLS-PSK with a
 * key derived from the device key (SECTION 9 rule 4 applies with that key).
 * 0x0050 on 3.x answers AUTH_STATUS_V2_REQUIRED (claimed) or
 * AUTH_STATUS_NOT_CONFIG (unclaimed). Key derivation, the record rules and
 * the session lifetime: Firmware_Unified docs/SECURITY_V3.md sections 9-12.
 *
 * Record-layer NACKs travel inside a sealed D->H frame as
 * [0xFF][cmd_lo][code]. The gate also sends code 0x00 when it cannot open
 * a frame due to a crypto error or lack of room.
 * The claim exclusion refusal is a dispatcher refusal like 0xFE oversize:
 * [0xFF][cmd_lo][0xFD], plaintext on an unclaimed device, sealed after a
 * claim. 0xF4 is reserved and never sent.
 * ========================================================================== */
#define OD_SEC2_SEALED_STATUS          0xE5u   /* first byte of a sealed D->H frame */
#define OD_SEC_NACK_RECORD             0xF1u   /* record malformed */
#define OD_SEC_NACK_REPLAY             0xF2u   /* counter not above the last accepted */
#define OD_SEC_NACK_INTEGRITY          0xF3u   /* tag check failed */
#define OD_GATE_CLAIM_MODE             0xFDu   /* refused during claim exclusion */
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
 *     It does not fully conform, and clients MUST still work with it except
 *     for retired colour scheme 8 and new claims (SECTION 15).
 *     2.x firmware is out of scope.
 *
 * 11.1 DISPLAY
 *   MUST
 *   (1) ADVERTISE BLE manufacturer-specific data, company id 0x2446, in the
 *       16-byte S MsdAdvertisement layout. Offsets count the 2-byte company
 *       id (most BLE APIs strip it: subtract 2). Bytes 2-12 dynamic (zeros
 *       when unused); 13 temperature as (T degC + 40) x 2; 14 battery voltage
 *       low 8 bits, 10 mV units; 15 status: bit 0 battery bit 8, bit 2 legacy
 *       claim mode (clear since spec 3.0), bit 3 session required.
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
 *       an ordinary upload aborts it. For marked owner and END acceptance
 *       rules, see 0x0085. For START, see rule (11).
 *  (10) REFUSE COMPRESSION IT CANNOT TAKE. A START with 4 or more payload
 *       bytes is compressed; refuse it with [0xFF][0x70] when
 *       transmission_modes bits 0 and 1 are both clear, or when the display
 *       cannot inflate.
 *  (11) ALLOW START TO REPLACE A TRANSFER. An admitted full-frame START
 *       aborts the current transfer at step 3 of CMD_FLASH_PRELOAD.
 *       Accepted marked END completes locally outside transfer
 *       replacement. Defer a subsequent START until local completion
 *       releases ownership. Disconnect aborts only the owner's abortable
 *       transfer (see 0x0085).
 *  (12) BE OPEN WITHOUT A KEY WHEN UNCLAIMED, except during claim exclusion
 *       (SECTION 15), where uploads get [0xFF][0x70][0xFD]. Legacy devices
 *       may signal a boot or gesture window via MSD bit 2.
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
 *   (4) Abort a legacy upload that has received no DATA for 60 s.
 *       See 0x0085 for marked upload inactivity and ACK rules.
 *   (5) Present a linear frame where the controller allows it; layout
 *       quirks are the last resort.
 *   MAY: any extension (11.8). An extension that is present MUST behave as
 *   specified, in particular:
 *   - COMPRESSION: zlib (RFC 1950), window at most 9 bits (CINFO <= 1), no
 *     preset dictionary, as [0x00][0x70][size:4 LE][zlib...] with at most 200
 *     zlib bytes inline; size equals the frame size. A display that inflates
 *     sets transmission_modes bit 0 (bit 1 is a deprecated alias that
 *     writers leave clear).
 *   - SECURITY (SEC2, SECTION 10) signals its state: MSD bit 2 legacy claim,
 *     MSD bit 3 claimed, IDENT flags 0x08 / 0x10 / 0x20, mDNS tls=1 when
 *     claimed, refusals [0x00][cmd_lo][0xFE] and [0xFF][cmd_lo][0xFD]. It
 *     clears legacy claim indicators since spec 3.0 and never gates 0x0043
 *     or 0x0046. Third-party firmware may implement it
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
 *       CMD_FLASH_PRELOAD for ordinary armed START and completion,
 *       and 0x0085 for all marked transfer deadlines.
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
 *  (11) ACCEPT OLD-FIRMWARE VARIATIONS for legacy panel uploads: a [0x00][0x72]
 *       in place of the last [0x00][0x71] (auto-END: send no END, wait for
 *       0x73 / 0x74); a late [0x00][0x72] just before [0x00][0x73]. For a
 *       panel upload, 0x73 means "the display reports a refresh". Restart a
 *       panel upload from START after any NACK to 0x70-0x72.
 *       For an ordinary stored upload, 0x73 reports a successful slot
 *       commit. Follow CMD_FLASH_PRELOAD. For multi-pass image storage,
 *       follow the exact 0x0085 ACK, explicit END and verification rules.
 *       Disable every automatic retry and fallback for that upload,
 *       including PIPE to Direct and compressed to uncompressed.
 *       Stop on a refused, lost or malformed armed START
 *       reply. Begin any retry with a new PRELOAD. Follow the disarm rule
 *       before a panel START after a confirmed or uncertain arm.
 *  (12) MAP REFUSALS: [0xFF][0x70][0x08][0x00] the display needs a config
 *       update; [0xFF][0x70][0x09][0x00] busy, retry a panel upload once
 *       after >= 5 s; [FF][70|80][0A][00] invalidated arm or
 *       destination unavailable for ordinary use, see CMD_FLASH_PRELOAD;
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
 *   Security (SEC2)      sessions, sealed frames, TLS          IDENT flag 0x08
 *   BLE claim (15)       create owner                         SEC2, 0x0054 flag 80 or direct 0x005A START
 *   Configuration write  0x0041 / 0x0042 / 0x0045              0x02 firmware_flags
 *                                                              CONFIG_READ_ONLY clear
 *   Pipe transfer        0x0080-0x0082 windowed upload         0x20 transmission_modes bit 4
 *   Partial update       0x0076                                0x20 partial_update_support != 0
 *   Drive modes          0x0085, packets 0xAE-0xB1, 0xB0       IDENT flag 0x01 CONFIG_DRIVEN
 *   Multi-pass image storage  2-8 pass images (12)           IDENT >= 10, LIST ACK and INFO per 13.1
 *   Qualified stores     per-store discovery and access (13)  IDENT >= 10 and valid STORE LIST ACK
 *   Ordered slideshow    owner order and navigation (14)      IDENT >= 10, STORE LIST cap SLIDESHOW
 *   Store bindings        board descriptor config (14.2)      IDENT >= 10, STORE LIST cap BINDINGS
 *   Qualified actions    explicit store slot (14.3)           IDENT >= 10, STORE LIST cap ACTION
 *   Firmware update      0x0051 ENTER_DFU, SMP, AppLoader      IDENT fw_target 0x01-0x06
 *   More colour schemes  SEVEN_COLOR (7), RGB (100-102)        color_scheme itself
 *   Joined melodies      0x0077 OD_BUZZER_APPEND               0x29 packet; error 0x02 to an
 *                                                              append for a configured buzzer = absent.
 *                                                              IDENT >= 11 states it before a frame
 *   Long WiFi passwords  0x26 password_ext, 33-61 bytes        IDENT >= 11
 *   Config secrets       never returned, an empty one keeps    IDENT >= 11
 *                        the stored one (4j)
 *   Device extras        buttons, sensors, LEDs, buzzer, deep  their config packets /
 *                        sleep, image store, NFC               opcodes
 *   There is no common capability field: each extension is detected from its
 *   own existing signal.
 *
 *   Discover multi-pass image storage on the intended store per 13.1.
 *   The legacy commands cannot establish it. Firmware meeting level 9
 *   continues to report 9 until it meets all applicable level 10
 *   requirements. Importing a header does not establish conformance.
 *
 *   Multi-pass image storage requires explicit mode selection. Warn before
 *   using EXPERIMENTAL. Use only qualified modes and no partial, delta,
 *   substitution or fallback. REJECT and SUBSTITUTE modes both skip for
 *   unknown or unsafe playback temperature. Mode 0 remains available
 *   separately. Qualified boards are ESP32 raw or SD, raw XIAO nRF52840
 *   and raw BG22 subject to memory, flash/OTA size, recovery storage and
 *   NOR identity. BG22 retains its eight-slot cap; all stores cap at 240.
 *   nRF54 and Telink lack multi-pass image storage. Existing awake TIMER,
 *   button and ESP32 WAKE support and monitoring limits still apply in
 *   addition to per-image checks.
 * ========================================================================== */
#define OD_IDENT_PROTO_MINOR_MAX       11u     /* READ_IDENT feature levels are independent of the spec major */
#define OD_STANDARD_PROTO_MINOR        9u      /* READ_IDENT proto_minor >= this: the display
                                                * conforms to SECTION 11 (@since 2.9) */

/* ==========================================================================
 * SECTION 12 -- MULTI-PASS IMAGE STORAGE
 * ==========================================================================
 * Image-store opcodes are in SECTION 1. See SECTION 11.8 for discovery.
 *
 * 12.1 IMAGE IDENTITY AND ADMISSION
 *
 * Use display 0's configured instance and the effective drive set. H is the
 * head index, M its mode index, P its pass count, S its resolved scheme, F the
 * uncompressed bytes of one pass and T = P * F. Pass j occupies logical bytes
 * [j * F, (j + 1) * F). Planes and controller halves are parts of the same
 * pass. Resolve scheme FF to the display scheme and compute F from the
 * effective mode geometry including layout, strides, planes and padding. Check
 * positive F, T <= UINT32_MAX and backend bounds before narrowing.
 * Multi-pass image storage admits only qualified independent full-screen
 * sequence-driven modes with P in 2-8. Mode 0 keeps its ordinary single-frame
 * contract. Multi-pass image storage rejects P=1 during render preparation,
 * START, import and playback. A legacy client could otherwise mistake
 * such an image for a mode-0 image with an identical digest. Live named
 * modes with P=1 remain available under their live rules.
 *
 * Qualification is target-local and matches board, panel IC and binding, exact
 * qualified controller recipe, mode, resolved geometry/map/layout/scheme/P,
 * BUSY parameters and behavior-affecting B1 and AE fields, decoded sequence,
 * patches, LUT selection and waveform contents, temperature policy and sleep
 * ending. Equivalent encoding, labels and unrelated modes do not determine
 * qualification. Require validated accessible LUTs, including CRC16, size,
 * inflation and target support. Require evidence that all accepted panel codes
 * and permitted policies and endings support independent repeated playback,
 * from varying prior glass, without a mandatory scrub or an external refresh
 * budget. Exclude prior-dependent, FAST, native, unsupported or malformed
 * modes and GRAY8. A restrictive configured window may narrow the tested
 * interval. Widening it, making it advisory or removing it requires
 * qualification for that behavior. Missing or withdrawn qualification makes a
 * group incompatible and preserves reservation.
 *
 * Preflight all passes with no panel I/O at START before erase and at
 * playback. Walk to the effective end for each pass, including patches and LUT
 * references, and require the executor's ordered budgets: one IMAGE of F for
 * packed rows, IMAGE for plane 0 then plane 1 with their respective part byte
 * counts, or IMAGE_SLICE 0/2 then 1/2 with their respective part byte counts
 * and qualified controller selections. Budgets must be positive and total
 * exactly F. Reject any missing, extra or mixed marker, and any form the
 * target cannot execute correctly. Check any qualified restriction on
 * uncompressed pixel codes during commit readback and playback. Later passes
 * may hold values established by earlier passes. Reject a mode if its
 * restrictions cannot be checked in bounded memory.
 *
 * Use CRC-32/ISO-HDLC, equivalent to zlib.crc32 with initial API CRC zero.
 * Serialize integers little-endian. D covers the complete T uncompressed
 * stored bytes in pass order, including in-frame padding. Exclude transport,
 * file/slot headers and inter-slot gaps. Zero is valid. The mode fingerprint
 * K is CRC-32 over the following concatenation. Items 1-2 form the raw,
 * unframed prefix. Only items 3-4 contribute records, each serialized as
 * type:u8 | body length:u16le | stored body.
 *
 * 1. ASCII ODK1 followed by the base ODF1 identity bytes at offsets 4-18.
 * 2. Configured panel_ic_type:u16le followed by a binding byte, 0 for default
 *    or 1 for alternate.
 * 3. Effective record B1 and then effective record AE for M, with their full
 *    stored bodies.
 * 4. For each pass, its effective record AF, including slot byte, stored CRC16
 *    and waveform data. Repeat a reused slot. A LUT slot FF contributes the
 *    three bytes AF 00 00. A missing required LUT fails verification.
 *
 * Use the first matching packet for the instance and mode or masked LUT ID as
 * the executor would. Unwrap alternate records to their inner type and body. K
 * includes the stored sleep sequence, AE encoding, patches, windows and tails.
 * Exclude packet numbers, unrelated modes, unreferenced LUTs and calibration.
 * Keep K per image. Recompute it for the current config and binding before
 * playback. A mismatch, missing mode or incompatible P/S/F prevents drawing and
 * leaves ordinary storage intact. CRC detects accidental corruption and
 * provides no medium authentication.
 *
 * 12.2 CONFIG ADMISSION
 *
 * For an image-store implementation applying this section, check config writes
 * at commit by walking the entire candidate generation to the config CRC
 * boundary and verifying required reads and record bounds, including bytes
 * needed to identify each record. Distinguish overflow of the 32-entry runtime
 * index from a malformed, truncated or unreadable walk. Track the first
 * relevant B1 and B4 and the loss of required default and alternate records.
 * Keep first-match semantics. Refuse a write that newly evicts a required
 * identity record. For an already oversized config, an unrelated edit is
 * allowed when both walks complete, the previously unindexed records retain
 * ordinal and bytes, no further required record is lost and both effective
 * identities are unchanged. See SECTION 4g for the commit refusal. Allow
 * restoring index coverage and re-evaluate store access separately. A failed
 * walk cannot establish absence of a candidate or the use of a map fallback.
 * Incomplete config evidence during selection stops the step.
 *
 * Compare the legacy bounded-index identity L and the checked full-walk
 * identity C, each expressed as the CRC-32 of ODF1 bytes 4-18. Prove the
 * identity E actually used by the current ordinary executor. With a read
 * failure E is unknown. For BWRY and GRAY4, both calculations include the
 * effective map and defined fallbacks. The card compares file identity and
 * never formats on config mismatch. Multi-pass image storage requires
 * complete config evidence and all required indexed default or alternate
 * records.
 *
 * 12.3 RAW STORE
 *
 * For raw storage prove medium and bounds and resolve pending recovery before
 * authorizing a new format. Read the entire superblock sector twice
 * independently, uncached. Require matching 32-byte prefixes, erased FF in
 * bytes 32-255 of both reads and identical bytes 256-4095. Those are the
 * ownership mark pages of 13.5; they never affect format recognition. A
 * fully erased sector is erased in all 4096 bytes. A recognized prefix
 * has IDIS at 0, version 1 or 2 at 4,
 * nonzero count at 5 (at most 32 for v1 and 240 for v2), zero at 6-7 and
 * 16-31, nonzero sector-aligned stride:u32le at 8 and geometry hash (v1) or
 * base identity CRC B_s (v2) at 12. Check count against the selected usable
 * capacity and stride. A stable syntactically valid prefix or fully erased
 * sector can still be the result of damage. A read failure or disagreement
 * leaves the store offline. IDIS with version FF is damaged. IDIS with an
 * unsupported non-FF version is preserved offline and reports that version.
 * Other nonblank unrecognized sectors are damaged. Never infer virgin storage
 * from missing magic.
 *
 * With a complete config walk, apply these rules in order.
 *
 * 1. A fully erased sector can be freshly initialized and a recognized v1 can
 *    be migrated destructively only with L = C = E and an unambiguous usable
 *    layout. A fresh format can discard surviving slot bytes even with an
 *    erased superblock. Re-upload v1 images after migration.
 * 2. For recognized v2 and unchanged stride/count, mount normally if B_s = L =
 *    C = E. It performs zero erases.
 * 3. For unchanged stride/count with L != C and E equal to either and matching
 *    B_s, expose only matching ordinary ODSL slots for playback, with INFO,
 *    LIST. Protect multi-pass reservations as occupied BAD and
 *    refuse writes and erase. Disarm is available. SLOT_DETAIL reports
 *    availability 8 where exposed.
 * 4. Preserve unresolved identity disagreement offline. With unchanged
 *    stride/count and a BWRY or GRAY4 identity mismatch, test a possible
 *    map-only change by holding identity bytes 0-13 fixed and comparing all
 *    256 final bytes against B_s. Preserve a possible map-only change offline.
 * 5. With L = C = E and an established changed base identity or stride/count,
 *    a geometry change can authorize the raw format procedure below. A
 *    mode-only edit gives no format authority. Incomplete evidence or
 *    unresolved selection leaves the store offline.
 *
 * Warn before a map change or config edit on a read-only mount that previously
 * playable stored images may go offline. For example a BWRY custom B1 just
 * past the runtime index may become effective when reordering brings it
 * inside, leaving an E4 store offline. Restore write access without deleting
 * images by installing a valid fully indexed config for the actual display
 * that preserves the stored map, geometry, stride and count. Never invent a
 * map to satisfy B_s. If the owner keeps the changed map, preserve the layout
 * until the owner initializes the store where SECTION 13 allows or
 * authorizes a physical factory reset. Discarded images require
 * re-upload. Factory reset also clears claim, bonds and config. ERASE_ALL
 * cannot repair an unmounted layout. UNCLAIM preserves images. Live uploads
 * remain available when permitted by the current config. An offline store
 * reports zero INFO geometry. A temporary per-image allocation failure does
 * not change a mounted INFO or prevent LIST. Check actual requirements
 * separately at begin, queue and draw.
 *
 * Use the existing IDIS v2 superblock, ordinary ODSL headers, addressable
 * count and ordinary stride. Let B = 32 for BG22 and ESP32 and B = 256 for
 * nRF52840. A multi-pass image uses P consecutive complete slots, H < count,
 * P <= count - H and F <= stride - B. Slot i begins at 4096 + i * stride. Logical
 * offset x uses slot H + floor(x / F) at offset B + (x mod F). Bound every
 * access by the selected range, pass boundaries and page rules. Only a head is
 * a draw address.
 *
 * Every member's first 32 bytes are as follows. Bytes 32 through B-1 are
 * erased FF.
 *
 *     Offset   Contents
 *     0-3      4F 44 4D 31 (ODM1)
 *     4-7      FC, S, P, pass index j
 *     8-11     pixel width and height, two u16le
 *     12-15    F:u32le
 *     16-19    D:u32le
 *     20-23    K:u32le
 *     24-27    H, M, 00, 00
 *     28-31    CRC-32 over bytes [0, 28)
 *
 * Require position i = H + j, P in 2-8, valid header CRCs and mutually
 * identical group fields H/M/P/S/geometry/F/D/K. Follow references only after
 * validating their bounds. Read at most eight constituent headers. A read
 * failure never means free. An erased header reads FREE. A complete orphan
 * continuation proven to have no complete matching group reads reusable
 * WRITING. A recognizable damaged header or incomplete head reads BAD. An
 * incompatible complete head reads BAD and keeps its continuations reserved.
 * Use the existing Nordic ODSL CRC over [0, 20) only for ODSL. Dispatch by
 * magic first. Legacy firmware treats ODM1 as free and can reclaim it after
 * rollback. Back up stored multi-pass images for rollback. A distinct magic
 * prevents an older player from drawing one pass as an ordinary image.
 *
 * Before any erase validate the complete destination run under exclusive
 * ownership. Admit only free or proven reusable slots, or exact replacement of
 * one complete group with the same H and P. Refuse overlaps, reserved members
 * of other groups and unclassified BAD data. Erase and verify the head stride
 * before START ACK. Erase and verify each later stride at its first payload
 * output. Write no header until all destinations are prepared and the complete
 * payload has passed readback, D and pixel checks. Program continuation
 * headers once in ascending order, verifying each, then publish H with one
 * program. Re-read all headers and recompute D from media after the last
 * program. Allow multi-pass image writes only on media qualified to preserve
 * payload during the header program, including the page shared on 32-byte
 * layouts. On detected post-program mismatch, erase and verify only the
 * failed head's first sector if ownership and medium are certain. A failed
 * verification or lost reply can leave a published group. Require inspection
 * before retry. An abort before publication releases ownership without
 * eager cleanup.
 *
 * Ordinary PRELOAD and armed ordinary Direct or PIPE START protect every
 * multi-pass image head, reserved continuation and recognizable invalid
 * ODM1 header. To erase a grouped head explicitly, erase and verify its
 * whole stride, releasing matching tails as WRITING. Refuse ERASE of a reserved
 * continuation. Allow explicit single-index ERASE of an orphan or corrupt
 * slot, without touching neighbors. ERASE_ALL erases and verifies header
 * sectors in ascending order, stopping at the first failure. An interrupted
 * erase may leave a visible header over corrupt payload, requiring explicit
 * retry. Never resume a slot erase, reclaim or ERASE_ALL after reboot. No
 * durable deletion is promised before ACK.
 *
 * Raw format and factory reset
 *
 * A raw store exposed through SECTION 13 keeps no recovery record, key
 * or RESET record, so nothing below can block it: it formats with the
 * recordless sequence below, is evaluated from its bytes after a cut, and
 * 13.4 governs its factory reset. Legacy commands follow the same rules.
 *
 * Resolve the selected physical store before mount or reset. Preserve
 * selection of the lowest enabled AUTO instance with identical duplicates
 * accepted and conflicting records at that instance unavailable. Use a durable
 * atomic recovery record outside the image store and settings wipes. Bind it
 * to immutable board ID, backing medium type, unique chip identity and
 * verified physical range. SPI bus, CS, instance, priority, partition label,
 * model and capacity are insufficient identifiers. Confirm the identity and
 * bounds again under ownership. A fixed controller identity substitutes for a
 * chip ID only if independent replacement is impossible. Keep version, phase,
 * CRC and the exact original and intended format prefixes. A normal
 * same-layout upgrade writes no recovery record.
 *
 * Unreadable or corrupt records, uncertain identity, same chip with different
 * bounds or a proven foreign pending record block mount, including ordinary
 * playback. Preserve a foreign record until the original store returns or a
 * new authorized physical factory reset replaces it. Restore the original
 * selection and range for recovery. With a clean record and reliable ordinary
 * selection, capacity and I/O but missing or unusable chip serial, allow
 * ordinary-only operation subject to the config rules. Withhold multi-pass
 * image storage and protect recognizable ODM1 reservations as occupied BAD.
 * On such a fixed part a newly authorized format uses the same erase and
 * verification order without phase records. A cut loses consent and
 * recovery starts at the clean-record rules with the actual evidence.
 *
 * For an authorized raw format, verify media, config and old bytes under one
 * exclusive hold. Persist and verify CLEARING, erase and verify the entire old
 * superblock sector, which also removes every ownership mark (13.5), erase
 * and verify the new header sectors, then persist and verify PUBLISHING.
 * Publish the new 32-byte prefix once and verify it. Clear
 * and confirm the record durably before mount. Failed steps leave the store
 * offline. Never program a torn page in place.
 *
 * On interruption the record cannot authorize an erase. After an exact match,
 * independently re-read the sector twice and recheck the config. Preserve
 * unsupported versions. Retry failed reads and repair incomplete config. If
 * either format phase finds all FF with L = C = E, or a valid v2 mountable
 * normally or read-only, retire the record and repeat the clean-record checks,
 * preserving any published slots. Also retire CLEARING on a recognized v1 or
 * v2 prefix exactly matching the saved original. Otherwise, for a proven
 * possible map-only change with a unique matching byte, preserve offline with
 * the record intact. Preserve any other stable
 * unresolved sector or layout offline with its record intact. Failed
 * retirement leaves the store offline. Recheck under the same lock after
 * retirement. A new format needs fresh authorization. Older firmware may have
 * published a different layout. A recognizable apparently new layout can also
 * be damaged. Neither history authorizes resuming old erases. Resolve
 * outstanding recovery before rollback.
 *
 * SECTION 13.4 governs factory reset on qualified-store builds. On the
 * legacy reset path, use independently proven current
 * selection, never a saved
 * record's address. A newly authorized physical reset can replace even a
 * foreign record with RESET. This discards the absent part's recovery
 * information and leaves its contents unsanitized. Try to persist RESET but
 * continue the authorized scrub if marker persistence fails. Erase and verify
 * the superblock sector and the entire slot area, trying every safely
 * reachable sector, stopping on loss of identity, bounds or ownership. Clear
 * the record only after full blank verification and never clear a
 * still-foreign record. Any failed record operation or any unverified byte
 * makes this attempt incomplete even if the store appears blank. A persisted
 * RESET blocks mount and cannot authorize a scrub by itself. Retry only with
 * authorized reset service on the original proven part; the erase stays
 * incomplete even when the later factory-reset stages finish. If marker
 * write and scrub both fail, durable isolation is uncertain. Verify a retry
 * before transfer of ownership. Config clear and UNCLAIM preserve recovery
 * records.
 * Factory reset never touches a card (12.4).
 *
 * 12.4 CARD STORE
 *
 * Keep /OD/NNN.ODF, FAT rules and ordinary ODF1 byte-compatible. A
 * qualified card also holds the ownership mark /OD/OWNER.ODM (13.5). One
 * multi-pass image file occupies one addressable index. A qualified card
 * backend recognizes the OD_ODF2_HEADER_SIZE-byte headers below, followed by
 * T bytes of contiguous passes. The magics are OD_ODF2_MAGIC and OD_ODP2_MAGIC.
 *
 *     Offset   ODF2 (committed)                  ODP2 (unfinished reservation)
 *     0-3      4F 44 46 32                       4F 44 50 32
 *     4-18     ODF1 identity bytes               same
 *     19       00                                H
 *     20-23    D:u32le                           zero
 *     24-27    M, P, S, 00                       same
 *     28-31    F:u32le                           same
 *     32-35    K:u32le                           same
 *     36-39    CRC-32 over its bytes [0, 36)     CRC-32 over its bytes [0, 36)
 *
 * Choose the parser by magic. An absent file at the slot path reports FREE.
 * For ordinary ODF1 keep the existing FITS rule: require magic, current
 * identity bytes 4-18 and exact length 24 + ordinary frame size to report
 * VALID with its stored digest. An ordinary file that fails FITS is BAD.
 * Verify the ordinary payload CRC when displayed. For ODF2 or ODP2 require
 * exact length 40 + T, P in 2-8, reserved zeros, valid header CRC and checked
 * bounds. Classify incomplete files by their observed state after the
 * operation: absent is FREE, an exact current ODP2 is a restartable BAD
 * reservation, and a torn or unrecognized file is BAD and requires explicit
 * erase. A structurally valid late ODF2 publication can still be listed and
 * requires payload verification at playback.
 *
 * The card is removable and unencrypted. A PC can place ordinary ODF1 files or
 * committed ODF2 files at managed paths. Apply the same format, current
 * identity and compatibility checks to imported files as to device-written
 * files. ODF2 must also match K/P/S/F and pass full payload CRC and pixel
 * checks before playback. An ODP2 is never playable and only an exact
 * reservation grants restart. A PC can read or replace the bytes, so CRCs
 * establish accidental integrity only. Inspect the current card for new
 * operations and preserve its identity through every guarded transaction.
 *
 * Keep ordinary same-card replacement and cleanup under the continuity rules
 * below. At ordinary PRELOAD and START check the existing magic independently
 * of ODF1 length and protect both ODF2 and ODP2 magic values even if the file
 * is malformed or incompatible. To accept an armed ordinary START, delete
 * any replaceable old file, create the replacement and reserve its full
 * length before the ACK.
 * Refuse with 0A if it cannot be opened and prepared. Write the frame as it
 * arrives and the ODF1 header last. Send 0x73 only after successful close.
 * On failed or aborted ordinary upload, remove the new destination file
 * when the transaction still has cleanup authority. If removal fails or after
 * power loss, classify whatever remains by FITS (absent is FREE, partial
 * file is BAD). Never clean up on a replacement card.
 *
 * Marked START and cleanup after a failed STORE_ONLY transfer never remove
 * a pathname. Explicit ERASE and ERASE_ALL remove the corresponding
 * image files on the verified current card and keep /OD/OWNER.ODM.
 * A config commit, unclaim or factory reset (13.4) removes no card file
 * and not the mark. The device never formats a card
 * or changes unmanaged files. An old reader sees ODF2 as BAD and an old
 * writer can delete ODF2 or ODP2 during ordinary replacement. Save
 * multi-pass image files before downgrade.
 *
 * New multi-pass image files use exclusive creation. Only a matching ODP2
 * at the exact regular-file path, with current identity, H, M/P/S/F/K, zeros,
 * exact length and CRC, permits explicit restart. It reports LIST BAD and
 * SLOT_DETAIL availability 7 with role 0, H=i, M/P/S/K and D=0. It cannot be
 * displayed.
 * Require exact destination classification at START on the card present
 * then. Reserve full length, write, sync and verify ODP2 before ACK.
 * For restart reopen and check the reservation under exclusive ownership
 * without create, truncate or unlink. Restart from file offset 40 and rewrite
 * every payload byte against the new START D. Invalid length, header or pass
 * count grants no restart rights. Replace a committed file only with separate
 * explicit user ERASE, followed by rediscovery. ERASE and ERASE_ALL may
 * delete managed multi-pass image files.
 *
 * On enabled sockets apply continuity from the first lookup through
 * verification and cleanup for all modifying transactions, including ordinary
 * Direct and PIPE, directory creation and erase. Verify live 16-byte
 * card ID and latch any removal before access. A removal permanently revokes
 * that transaction. Check current ID and removal generation before each
 * physical sector write, including FAT, directory, allocation, sync and close
 * writes, and recheck at sync and verification. Propagate failure to the disk
 * and mount layers. On failed continuity or uncertain write, revoke write
 * authority and discard mount and dirty state without sync, close or unlink.
 * STORE_ONLY cancellation always uses discard-only teardown. Ordinary
 * cancellation may close and clean up on proven same-card continuity with
 * checks before unlink and after close. No cleanup on a replacement mount.
 * FAT serial, sampled presence and CMD13 alone are insufficient. Require
 * pin validation, a removal latch and measured bounds proving no
 * replacement can accept an in-flight write or a write after the final
 * check. Gate multi-pass image storage and playback together. On unqualified
 * sockets keep ODF1, project imported ODF2/ODP2 as BAD, protect their magic
 * against ordinary replacement and refuse multi-pass image storage.
 * Guarded ordinary transfers must continue to meet their existing ACK, DATA,
 * END and post-ACK timing.
 *
 * After receiving T bytes, sync and read back the entire payload, checking D
 * and pixel codes before publication. Publish the final ODF2 header last, sync
 * and close. That last sector rewrite can also affect up to 472 payload bytes.
 * Under continuing card ownership discard writer, filesystem and disk caches.
 * Remount the same guarded card without device reinitialization and reopen
 * read-only. Verify exact directory length, exact final header, fresh D from
 * media, successful reader close and final continuity before 73. Errors after
 * END ACK report 74. Never clean up a failed STORE_ONLY transfer by
 * pathname. A matching reservation can restart from zero. A torn or unknown
 * file needs explicit erase. A late failure can leave a header-valid file
 * visible. FAT gives no atomic replacement guarantee.
 *
 * For multi-pass playback from SD, require a contiguous PSRAM allocation of
 * T within the board limit. Estimate per-image memory at queue and check
 * again at service. Verify the reopened identity and complete payload while
 * staging. Close and release card access and bus before panel power. Use the
 * verified buffer throughout. An isolated file read failure can skip that
 * candidate after bounded retry only with a healthy same volume, successful
 * cleanup and independent directory access. Uncertain filesystem, volume,
 * bus or common allocation stops selection. Retain hints or rescan on the
 * next trigger.
 * Preserve LIST truncation/detail refusal on I/O error.
 *
 * 12.5 BINDING AND PLAYBACK
 *
 * Qualify the exact first B4 body or proven absence on a fixed-controller
 * board. With proven absence on a qualified fixed-controller board, bind the
 * default set without probing and use K binding byte 0. A dual-controller
 * board requires an approved recipe. For a recipe that probes, multi-pass
 * image storage and playback require a successful result. Share successful
 * MATCH and NO_MATCH with existing drive paths for the current config
 * generation and instance. MATCH uses only the alternate. NO_MATCH uses only
 * the default. An unusable or unqualified recipe is incompatible. A pending
 * or failed probe gives no usable binding for this extension. A failed
 * read is never a successful non-match. Keep failures specific to multi-pass
 * image storage and playback latched until reset, deep wake, config change,
 * presence failure, BUSY timeout or a successful live probe. An unrun
 * power refusal can retry on a later demand. Preserve the live probe and
 * fallback rules.
 *
 * Read side-effect-free metadata before choosing. Enumerate qualified possible
 * sets matching M/P/S/F and K without inferring hardware from the file. If
 * none matches, skip without probing. Before probing reject candidates already
 * excluded by temperature, memory, known-panel rule or earlier refusal.
 * Release physical store access to prepare the tentative choice and reopen
 * only after releasing panel power. Compare config/medium generation,
 * H/M/P/S/D/K and actual binding before queue. A changed medium, generation or
 * uncertain ownership stops selection. One identification attempt per
 * selection or explicit demand, and one shared attempt per WAKE event. With no
 * pending demand, boot, wake and invalidation do not start probes. No negative
 * binding evidence persists across deep sleep, so an unresolved mismatch can
 * consume one identification cycle on each eligible wake. Qualify that energy
 * cost.
 *
 * For an otherwise admissible host request refused solely for pending
 * identification, reserve service time and a sleep hold and post or coalesce
 * one bounded request while the requesting link remains connected. Complete or
 * cancel it, including releasing its hold, within five seconds of first
 * posting. Coalescing cannot extend the deadline. Do not replay the command,
 * report unsolicited completion or schedule automatic retry. The action path
 * prepares its pick in the current step. A probe capable of resetting the
 * controller clears displayed etag, partial RAM and warm reuse before probing,
 * even if aborted. Shut down any warm drive with its original controller/pins
 * first and require a full refresh before any further partial write. Keep
 * glass evidence only when the probe cannot refresh.
 *
 * For a restrictive glass interval [G_lo, G_hi], qualify sensor high and low
 * error bounds E_high and E_low with outward rounding, sample age, instrument
 * uncertainty, thermal lag and operating drift through the full waveform.
 * Evaluate a fresh signed whole-degree reading against
 * [G_lo + E_high, G_hi - E_low] intersected with [-128, 126], using widened
 * arithmetic. An empty interval is incompatible. A stale, missing or
 * unsupported sample is unknown.
 * Unrestricted and ADVISORY modes can draw without a sample. REJECT and
 * SUBSTITUTE both skip on unknown or outside the adjusted interval. Stored
 * playback never substitutes. Use one fresh sample for the selection step and
 * take another after verification just before pass 0. Qualify automatic
 * navigation against repeated staging and dropped draws near the window edge.
 * Narrow the automatic pre-probe filter by the measured worst pre-pass drift
 * if required, and withhold automatic qualification if the interval is empty
 * or repeatable thermal oscillation remains. There is no upload temperature
 * gate. The final sample authorizes the complete sequence. TEMP_PATCH samples
 * separately at the start of its pass, including its unknown branch, and
 * cannot change eligibility or select a different mode. Detail reports the
 * source and uses the same sample for availability, without panel power.
 *
 * Queue ACK means accepted, with identity including role, D and K checked
 * again before activation. Check config, binding, medium, policy and resources
 * under ownership. A refusal changes neither pending work nor cursor. Defer an
 * accepted draw during temporary ownership conflicts, and drop it if its
 * identity or final eligibility fails. A WAKE step uses an admission snapshot
 * from before preparation. Recheck admitted host activity (including brief
 * admissions), claim, battery, safe mode and sleep through preparation,
 * queueing and staging. Serialize final authorization with owner admission
 * before the first image command. Once started, host activity alone does not
 * interrupt subsequent passes. A replacement has its own authorization and
 * cannot be cancelled by the old job. Preserve gates for raw panel ownership,
 * pending draws and transfers.
 *
 * For stored multi-pass playback from raw slots, including unrestricted and
 * repeated draws, verify headers and independently read all T payload bytes,
 * D and pixel rules before any image command. Keep the physical store and
 * drive context held through playback. Save the cumulative CRC after each pass.
 * During the streaming drive, verify the exact scratch bytes and pixel codes
 * before sending, and compare each pass checkpoint before sending the last
 * chunk that permits refresh. A mismatch withholds that chunk and suppresses
 * that and later refreshes. SD drives only from the verified staged buffer.
 * Clear etag before the first image command. Begin pass 0 and finish each
 * pass once with ownership retained until completion. Stop all panel clocks
 * on the first read, bus, sequence or BUSY fault and release resources once.
 * After failure treat a started draw as unknown and restart at pass 0 on a
 * later accepted request.
 * Record glass identity only on complete success.
 *
 * For a failed payload scan, require two independent complete scans under
 * continuous ownership with identical metadata and the same wrong computed D,
 * or the same invalid code at the same offset with equal computed digests,
 * before remembering BAD. Revalidate raw headers and bypass caches. For SD
 * reopen read-only with discarded caches and verified same-card continuity and
 * cleanup. Otherwise treat the draw as failed without recording a payload
 * hint. A streaming mismatch, failed commit, I/O error, lost ownership,
 * resource/temperature miss or panel fault does not establish BAD. A hint
 * binds to physical medium, config and H/D/K. Require fresh structural
 * identity for a hit. Invalidate affected hints before any mutation, even an
 * aborted one, and clear on format, config commit, reset or medium change. If
 * hints survive a power-latch wake, confirm durable invalidation before a
 * mutation can make an old tuple match repaired content. Keep hints bounded
 * and separate from retained glass evidence. Their eviction only means a later
 * draw may fail verification again.
 * ========================================================================== */

/* ==========================================================================
 * SECTION 13 -- QUALIFIED IMAGE STORES (optional, 2.14)
 * ==========================================================================
 *
 * 13.1 DISCOVERY AND FRAMING
 *
 * Require READ_IDENT proto_minor >= 10 and a well-formed LIST ACK before
 * using this extension. LIST works with zero stores. A timeout, unknown
 * opcode, gate refusal or malformed reply establishes no capability.
 * Reconfirm after reconnect, reset or config change. An advertised minor is
 * subject to 0x0046's implemented revision rule. Require the applicable
 * LIST capabilities and per-store INFO flags before using an operation.
 *
 * Tables below omit the request prefix [00][58][sub] and ACK prefix
 * [00][58][sub]. Integers are unsigned little-endian unless marked BE.
 * Sizes in brackets are byte counts. No trailing bytes unless specified.
 * A reference R = [id:1][binding:8]. ID is the stable configured location
 * (00..FE); FF is reserved. Binding is an opaque nonzero byte string.
 * A slot is one byte, within INFO's slot count and always below F0.
 * An application NACK is exactly [FF][58][error][sub], even for unknown
 * subcommands (00 if absent). Generic two- or three-byte gate replies
 * keep their usual framing. E.g. [00][58][FE] is AUTH_REQUIRED, never
 * a STORE ACK. Check sealing, status, echo, subcommand, exact lengths and
 * echoed request fields. Keep at most one STORE request outstanding on
 * a connection. Send replies only to the original connection and session
 * generation. After a lost, abandoned or unusable reply, close the
 * connection before sending another STORE request. Discard late replies
 * from the old connection. Rediscover and inspect an uncertain mutation's
 * outcome; never automatically retry the mutation.
 *
 * LIST              [start:1][limit:1]
 *                 -> [capabilities:2][next:1][count:1][ids:count]
 * INFO              [id:1]
 *                 -> [id:1][backend:1][location:1][state:1][flags:2]
 *                    [slots:1][frame_bytes:4][stride_bytes:4]
 *                    [region_bytes:4][erase_bytes:4][binding:8]
 * SLOT_LIST         [R][start:1][limit:1]
 *                 -> [R][start:1][count:1][records:count*6]
 * SLOT_DETAIL       [R][slot:1] -> [R][detail:18]
 * ADOPT             [R] -> [new R]
 * INITIALIZE        [R][expected_state:1][options:1] -> [new R]
 * WRITE_START       [R][slot:1][guard:1][old_D:4][old_K:4]
 *                    [start_cmd:2 BE][start_body]
 *                 -> [R][slot:1][start_cmd:2 BE][start_ack_body]
 * DISPLAY           [R][slot:1][D:4][K:4] -> [R][slot:1]
 * ERASE             [R][slot:1][state:1][D:4][K:4] -> [R][slot:1]
 * ERASE_ALL         [R] -> [R]
 *
 * LIST describes the IDs configured at the time of that page, including
 * unavailable locations. Start at zero. List IDs >= start in strictly
 * increasing order. Next is the last returned ID plus one when more exist,
 * FF at end. Start FF produces an empty terminal page. Every empty page
 * has next FF. Restart enumeration after any known configuration change.
 * Separate pages are independent samples.
 *
 * INFO reports only evaluated, read-only evidence. Never invoke a mount
 * path that can write, initialize, recover by writing, or offer an absent
 * location's operation on another store. Backend and location describe the
 * configured endpoint even when absent. INFO uses the
 * OD_STORE_BACKEND_* values. The backend byte in legacy 0x0047 uses
 * OD_FLASH_BACKEND_SD_CARD. LEGACY marks the single source
 * currently selected by the legacy contract, even if unavailable.
 * Slots and frame_bytes describe the current known layout; stride_bytes,
 * region_bytes and erase_bytes describe the verified raw stride, image
 * region and erase granularity, respectively. All unavailable or
 * inapplicable values are zero, including raw geometry on SD. ABSENT
 * means a missing medium, BLANK a raw format sector proven erased under
 * SECTION 12.3 (other image sectors are not read), FOREIGN an
 * unrecognized format, INCOMPATIBLE a recognized layout incompatible with
 * current requirements, and UNKNOWN insufficient read-only evidence.
 * AVAILABLE is a usable adopted store; READ_ONLY is readable with no
 * qualified media writes, including a compatible unadopted store.
 * A raw store's state comes from two independent stable reads of its
 * format sector under SECTION 12.3. All 4096 bytes FF is BLANK. IDIS at
 * offset 0 with a damaged prefix (version FF, a field outside 12.3's
 * rules or a non-FF byte in 32-255) or an unsupported version is
 * INCOMPATIBLE. Anything else without IDIS at offset 0 is FOREIGN,
 * including an all-FF 32-byte prefix followed by any non-FF byte.
 * Mark page content decides adoption only, never these states, but both
 * reads must agree on it. Failed or disagreeing reads give UNKNOWN. Legacy
 * operation availability follows the legacy contract. No geometry field
 * is an absolute address.
 * An unknown backend or state cannot establish operation availability.
 *
 * Flags describe operations available under the sampled medium and policy.
 * The host requires the corresponding recognized flag or capability bit
 * before each operation. Ignore unrecognized capability bits when decoding
 * a LIST ACK. An unrecognized bit never grants authority.
 * An AVAILABLE store sets ADOPTED because a current ownership mark (13.5)
 * proves adoption of that layout. A zero binding permits only the LEGACY flag.
 * ABSENT and UNKNOWN permit only LEGACY regardless of binding.
 * BLANK, FOREIGN and INCOMPATIBLE may additionally set INITIALIZE when
 * the raw region meets 13.2's proof requirements. SD never sets
 * INITIALIZE. Mask WRITE, DISPLAY and ERASE flags without adoption.
 * INFO and LIST can return state while an operation is busy,
 * from a coherent evaluated snapshot. Invalidate before publishing a
 * changed config or detected medium. Dynamic admission rechecks still apply.
 *
 * SLOT_LIST returns six-byte 0x0048 records and repeats the requested
 * start. The SLOT_DETAIL detail is:
 *
 *     Offset   Contents
 *     0        slot
 *     1        LIST state
 *     2        bits 0..1 role: 0 ungrouped, 1 head, 2 member, 3 reserved
 *              and invalid; bits 2..5 zero; bits 6..7 temperature source:
 *              0 fresh usable, 1 configured unknown/stale, 2 absent or
 *              unsupported, 3 reserved
 *     3        H (the slot for role 0)
 *     4-6      M, P, S
 *     7        availability of the image at H
 *     8-11     D (including on members)
 *     12-15    K (including on members)
 *     16-17    inclusive adjusted signed int8 sensor bounds in degrees C,
 *              or sentinel 7F 7F
 *
 * Availability: 0 eligible at the sampled instant; 1 absent, incomplete
 * or corrupt; 2 incompatible or unqualified; 3 outside the adjusted sensor
 * window; 4 required sample unknown; 5 controller identification pending
 * or failed; 6 insufficient staging memory; 7 matching unfinished SD
 * reservation; 8 read-only legacy map (every successfully read slot).
 * Check structure and possible qualified sets, then confirmed payload
 * failure, binding, actual set, temperature and memory. 5 requires at
 * least one possible qualified match. 3..6 preserve VALID and D on a head.
 * A later confirmed incompatibility can yield BAD/2. A matching confirmed
 * payload failure yields BAD/1 on the head before binding, temperature or
 * memory checks. Complete incompatible or confirmed-bad groups keep roles,
 * reservations and stored D/K in detail. D is metadata. Ordinary VALID
 * has M=0, P=1, base S, stored D, K=0. Invalid ungrouped entries have zero
 * M/P/S/D/K except matching ODP2, which reports role 0, H=slot, its
 * M/P/S/K, D=0, BAD/7. SD has no continuation slots. Normal selection for
 * stored multi-pass playback requires VALID role 1, availability 0. A
 * legacy-map read-only slot uses the LIST state, role 0, sampled source
 * bits and H=slot, with the ordinary fields for VALID ODSL and zero
 * M/P/S/D/K otherwise. Availability 8 overrides all others, including for
 * FREE. Runtime ordinary-only fallback disables SLOT_DETAIL. FREE with
 * availability 1 can establish capability (below).
 * Report bounds on a bound compatible restrictive head and members even
 * with missing/outside samples or staging shortfall. Intersect
 * [G_lo + E_high, G_hi - E_low] with [-128,126] using widened signed
 * arithmetic (SECTION 12). An empty intersection fails qualification.
 * Ordinary, advisory, unbound, read-only, unfinished, corrupt and
 * incompatible entries use 7F 7F. Hosts reject mixed sentinels or
 * inverted bounds. A sentinel or absent/reserved source gives no evidence
 * of restrictive-mode eligibility. Example: G_lo=25, G_hi=30, E_high=2,
 * E_low=1, sensor=26 gives availability 3 and bytes 1B 1D. SLOT_DETAIL
 * samples the configured source even for FREE, estimates staging without
 * reservation and scans no payload. A fresh sample cannot promise later
 * eligibility.
 * SLOT_LIST start is a cursor, valid for every byte value including
 * F0..FF. After admission, a start at or above slot_count returns count
 * zero and no records. Otherwise records are consecutive beginning at
 * start. Advance by returned count through INFO's slot_count. Pages may
 * change within the same binding. Treat a mismatched binding, wrong index or
 * illegal count as failure; re-read INFO on a changed or stale binding.
 * SLOT_LIST/DETAIL do not power or identify the panel.
 *
 * For multi-pass image storage on a qualified store, discover CMD_STORE
 * and read INFO for the intended store. Require a recognized raw or SD
 * backend, SLOT_DETAIL flag and a valid indexed SLOT_DETAIL ACK on that
 * binding with availability other than 8. Before a marked WRITE_START
 * require WRITE_NAMED as well. Apply the remaining SECTION 11.8 mode and
 * qualification rules. Reconfirm after any binding change, even when
 * the configured ID stays the same.
 *
 * Limits are 1..32 records per page. For every page the device sends the
 * largest count that fits both the requested limit and its transmit
 * budget. Count zero is allowed only at end. Refuse a read failure as IO
 * rather than truncate it into a seemingly successful page. If even one
 * required record does not fit, return MTU if the error fits. No
 * fragmentation. BLE fits a request if ATT MTU >= plaintext frame
 * length + 3 (plain) or + 19 (SEC2), and a response if >= length + 3
 * (plain) or + 20 (SEC2). The 34-byte INFO needs ATT MTU 37 / 54;
 * indexed SLOT_DETAIL needs 33 / 50. The 37-byte compressed marked
 * WRITE_START needs ATT MTU 40 / 56. A page's fixed response overhead
 * is 7 bytes for LIST and 14 for SLOT_LIST.
 *
 * 13.2 OWNERSHIP, ADOPTION AND INITIALIZATION
 *
 * Apply generic dispatcher and session gates before handling any request.
 * LIST, INFO, SLOT_LIST, SLOT_DETAIL and SLIDESHOW_INFO use those ordinary
 * gates. All other recognized subcommands arrive outside claim mode and
 * need authorization:
 *   - CLAIMED: a live sealed SEC2 owner session over BLE, or a completed
 *     LAN TLS session, whose key only the owner has.
 *   - UNCLAIMED: none. Accept them in plaintext from the connected BLE or
 *     LAN peer.
 *   - LOCKED: never authorized.
 * If the generic gates admit the frame but authorization fails, return
 * FORBIDDEN before examining its body or querying media or offer state. Advertise only operations
 * for which these rules can be met.
 *
 * RISK: anyone in Bluetooth range of an unclaimed display, or on its
 * network, can replace or erase its stored images, initialize its raw
 * store and change its slideshow. Claim the display to prevent this. A host SHOULD say so
 * before it stores images on an unclaimed display.
 *
 * Over LAN, and over BLE to an unclaimed display, the connection takes
 * the place of the session wherever this section and 13.3 refer to one:
 * bindings, the initialization offer and an upload belong to it and end
 * with it. LAN has no PIPE, so INFO omits WRITE_PIPE there. Any
 * claim ends them too, from the moment its ownership record can be
 * written. Adopted stores and their images survive a claim.
 *
 * Firmware before 4.1 returns FORBIDDEN for these subcommands while
 * unclaimed and over LAN. To tell, a host sends an empty ADOPT, [00][58][05]: it
 * changes nothing, and gives FORBIDDEN on that firmware and MALFORMED or
 * UNSUPPORTED on later firmware. An INFO offering ADOPT or INITIALIZE
 * on that connection shows the same. After FORBIDDEN, use a sealed BLE
 * owner session, claiming the display first if needed.
 *
 * SECTION 14.1 gives the slideshow subcommands' admission rules.
 * For the other subcommands, take the first applicable refusal in this order.
 *   1. Decode shape and intrinsic fields. Bad lengths, reserved fields,
 *      zero bindings and invalid field combinations give MALFORMED.
 *      Unknown and reserved subcommands give UNSUPPORTED. See 13.3 for
 *      START selectors.
 *   2. Evaluate the reference. An unconfigured INFO ID gives
 *      UNKNOWN_STORE. A nonzero reference that no longer matches gives
 *      STALE, even after removal or deconfiguration. Details of the
 *      current store never override STALE.
 *   3. A still-current, proven binding with temporary media
 *      unavailability gives UNAVAILABLE. If continuity is uncertain,
 *      invalidate the binding and give STALE.
 *   4. For WRITE_START, DISPLAY, ERASE or ERASE_ALL, a still-current
 *      unadopted medium gives FORBIDDEN. A recognized form unsupported
 *      by the current store or origin gives UNSUPPORTED.
 *   5. Return BUSY if incompatible work holds the required ownership.
 *      Then check guards, confirmation, capacity and reply budget. SLOT_DETAIL, WRITE_START,
 *      DISPLAY and ERASE return CONFLICT for a slot below F0 at or above
 *      the current slot_count. A changed slot guard also gives CONFLICT.
 *      Use CONFIRMATION for invalid or absent required owner proof,
 *      CAPACITY for insufficient room, MTU for insufficient frame budget,
 *      and IO for a failed read, persistence or verification.
 *
 * Use coherent known state for earlier refusals. When ownership contention
 * prevents a required check, return BUSY before accessing the medium.
 * Preserve panel/config policy, multi-pass image protections and the one
 * active transfer. Refusal never selects another store or authorizes
 * mutation.
 *
 * An ID identifies a location, never the inserted medium. A binding
 * represents proof of a specific medium, layout, config and live presence
 * at that location. For adopted media this uses the ownership mark on the
 * medium (13.5), whose nonce names the adopted incarnation, checked
 * against independently verified live physical identity and bounds. A RAM
 * counter, JEDEC model, filesystem label, digest or a mark without the
 * live identity check is insufficient. A fixed identity can
 * stand for a part only where independent replacement is impossible.
 * Unadopted media may expose a read-only evidence binding, usable for
 * inspection, ADOPT or INITIALIZE only. None can establish continuity
 * merely from matching data. Recheck under exclusive ownership before
 * opening a destination, queued access, erase or publishing changes and
 * hold continuity through I/O. If continuity is uncertain, fail closed
 * on writes and invalidate bindings, pending work and media-local hints.
 * Revalidate on power-up. Normal sleep of a proven fixed part does not
 * change its persistent incarnation.
 *
 * Issue bindings per connection and never accept one from a different
 * connection, session generation, boot, config or media/layout incarnation.
 * Invalidate a live binding on removal or uncertain continuity even if
 * the same medium returns. Never recycle a binding for a different proof
 * on the same device. A pending command cannot silently acquire a new
 * binding or run against another medium. No writes to the medium on
 * refused admission.
 *
 * ADOPT requires a current unadopted binding and an explicit human
 * decision made after INFO. Confirm compatible layout and proven media identity with
 * read-only inspection. Write a fresh ADOPTED mark with a new nonce and
 * verify it uncached under 13.5, then ACK with a fresh binding for the
 * same ID. Preserve every image byte: on a raw store ADOPT programs one
 * erased mark page and erases nothing; on SD it replaces only
 * /OD/OWNER.ODM. A cut before the ACK leaves the store unadopted, or
 * adopted if the complete mark survived. An already adopted store is a
 * CONFLICT. A raw store with no usable mark page gives CAPACITY. The device keeps no
 * ownership record of its own; unclaim and config clear leave marks in
 * place.
 *
 * INITIALIZE is only for a board-approved raw image region with proven
 * media identity, current physical bounds, verified non-overlap and
 * independent stable reads of the relevant format sector. SD stays
 * ADOPT-only. Never offer or admit INITIALIZE for a current adoption: an
 * AVAILABLE store or an adopted, compatible READ_ONLY layout. An
 * incompatible layout under an earlier mark can be initialized after
 * proving the current bounds, identity and eligibility under SECTION 12;
 * erasing the format sector removes the earlier mark. A damaged IDIS
 * prefix or an unsupported version is INCOMPATIBLE and can be offered;
 * for an unsupported version the host first offers firmware that
 * supports it. Every store that sets INITIALIZE accepts SCRUB.
 *
 * Every R that INFO issues with INITIALIZE set is an evidence binding,
 * also when an earlier mark exists on the medium. It stands for the
 * inspected format sector, config, medium, bounds, non-overlap and
 * layout. The device keeps that evidence; INFO carries no
 * digest. Any change in it issues a new binding, even when the state
 * stays the same.
 *
 * Each session holds at most one initialization offer. Every INFO
 * request that passes the generic gates clears it, whatever its store or
 * outcome, including a NACK. An INFO ACK with INITIALIZE set then grants
 * a new offer for its R. Sleep, session end, config change and
 * invalidation of R also clear it. Other subcommands leave it unchanged.
 * Before the host sends INITIALIZE, it MUST identify the specific device,
 * location, observed state and destructive effect, including whether it
 * asks for SCRUB, to the human user and obtain explicit consent. The host
 * tells the user when earlier matching
 * configuration or firmware could recover existing images before offering
 * initialization of an incompatible layout. The device enforces no
 * consent window; a host may expire its own prompt. If the session has
 * read INFO for another store since, re-read INFO and send only when R
 * and state match what the user saw. Never retry INITIALIZE
 * automatically.
 *
 * The body is exactly R, expected_state and options. expected_state is
 * the INFO state the user saw: BLANK, FOREIGN or INCOMPATIBLE. Options
 * bit 0 (OD_STORE_INITIALIZE_SCRUB) asks for a scrub; bits 1-7 are
 * reserved and must be zero. Any other length, state value or a reserved
 * option bit is MALFORMED, so nine- and ten-byte bodies are refused. 0x07
 * is reserved and gives UNSUPPORTED. A generic gate refusal or FORBIDDEN
 * leaves the offer in place. Once authorization passes and the
 * subcommand is recognized
 * as INITIALIZE, consume the session's offer before checking the body.
 * The same attempt may use the consumed offer. Every refusal of that
 * attempt, MALFORMED included, leaves no offer; another attempt needs a
 * fresh INFO and consent.
 *
 * Take the first applicable refusal in this order. Steps 1 to 3 use
 * coherent known state and run before ownership is taken.
 *   1. MALFORMED, then STALE for a reference already known stale, under
 *      13.2 steps 1 and 2. As for every store subcommand this precedes
 *      BUSY; only STALE found by the locked re-proof in step 5 ranks
 *      after BUSY.
 *   2. A temporarily unavailable medium whose continuity is still
 *      proven gives UNAVAILABLE and leaves R current. If
 *      unavailability leaves continuity uncertain, invalidate R and give
 *      STALE.
 *   3. A store outside a board-approved raw region, including any SD
 *      store, gives UNSUPPORTED.
 *   4. BUSY if incompatible work holds the store.
 *   5. Under exclusive ownership repeat independent stable reads of the
 *      format sector and re-prove media identity, bounds, non-overlap
 *      and config. A failed read gives IO and leaves R current only while
 *      continuity is independently proven. A failed read or unavailable
 *      medium that prevents proving continuity, or any difference from
 *      what R stands for, or failed identity, bounds or non-overlap
 *      proof, invalidates R and gives STALE.
 *   6. A current adoption, or a current state other than expected_state,
 *      gives CONFLICT.
 *   7. An absent offer, or one for another R, gives CONFIRMATION.
 *   8. MTU if the reply cannot fit.
 * Recheck the authorization immediately before the first write: the same
 * live owner session, or the same connection with its authorization
 * unchanged. A
 * cached address supplies no erase authority.
 *
 * On admission, under exclusive ownership: erase and verify the whole
 * format sector, which removes every earlier mark; erase and verify each
 * slot header sector, or with SCRUB every sector of the image region;
 * publish the new 32-byte prefix once and verify it; then program a fresh
 * ADOPTED mark with a new nonce in page 1 under 13.5 and verify it before
 * reporting success. INITIALIZE writes no SECTION 12 recovery record.
 * ACK uses the same ID with a new binding. INFO then reports AVAILABLE
 * and ADOPTED for that layout. Finish locally after disconnect only while
 * ownership and identity are certain; a failed or lost reply can leave an
 * incomplete operation. After a cut, re-evaluate read-only under SECTION
 * 12: the bytes read BLANK, FOREIGN, a compatible unadopted layout, or
 * AVAILABLE if the complete mark survived.
 * Any further erase requires fresh admission and consent.
 *
 * Without SCRUB, earlier payload bytes can survive in slot strides. No
 * firmware path reads them: slots are reached only through a valid
 * prefix and every upload erases its destination first. SCRUB is the
 * only sanitization INITIALIZE gives. Allow the reply up to
 * 0.4 s x (region_bytes / erase_bytes) + 20 s, plus 2 s per MiB of
 * region_bytes with SCRUB, using INFO's values.
 *
 * 13.3 QUALIFIED IMAGE OPERATIONS
 *
 * Require adoption for WRITE_START, DISPLAY, ERASE and ERASE_ALL. Before a
 * guarded operation, read the target slot under the current R. Use
 * SLOT_DETAIL for state, D and K when exposed, including multi-pass image
 * and reservation metadata. Otherwise use SLOT_LIST state and the ordinary
 * VALID digest (D), with K=0. In this ordinary projection WRITING has
 * D=0xFFFFFFFF and other non-VALID states have D=0. The device uses the
 * same projection when checking a guard, regardless of earlier reads.
 * Never combine metadata from different references, slots or snapshots.
 * Re-read under a fresh binding after STALE before any new decision.
 *
 * DISPLAY checks an eligible ordinary slot or multi-pass image head and
 * exact D/K.
 * When the matching image is blocked by SLOT_DETAIL availability 3..6,
 * return UNAVAILABLE. The host may explicitly retry on the same binding
 * once eligible. Other slot eligibility failures give CONFLICT unless
 * an earlier refusal in 13.2 applies. Preserve authorized ordinary
 * playback on the legacy-map read-only layout.
 * ERASE also checks the supplied state. FREE (FF) is a valid state field.
 * A FREE destination or a reserved continuation gives CONFLICT. Compare
 * guards against current target metadata under exclusive ownership before
 * changing the medium or admitting the draw.
 * Apply 0x0049/SECTION 12 rules to the selected store for ERASE and ERASE_ALL,
 * including multi-pass image and card-file protections. ACK means erase
 * operations completed and verified. This is logical deletion, not
 * sanitization.
 * DISPLAY ACK means queued. Recheck identity, role, digest, fingerprint
 * and all playback eligibility before access, as in SECTION 12. A replaced
 * or unproven medium drops the draw. Refusal preserves other pending work.
 *
 * WRITE_START selects and opens its destination directly. It never sets
 * or uses a PRELOAD arm. While a competing transfer, arm on the requesting
 * connection, or incompatible owner holds the resource, return BUSY
 * without touching it. For EMPTY require an unused/reusable destination
 * per the legacy ordinary or multi-pass image storage rules and
 * old_D=old_K=0. EXACT is only for Direct or PIPE, with old_K=0. It checks a current compatible VALID
 * ordinary image with the supplied old_D. Multi-pass images need explicit
 * ERASE first. RESTART is only for a marked START on a matching unfinished
 * SD reservation under SECTION 12, with old_D=0 and old_K the fingerprint from
 * SLOT_DETAIL availability 7. Revalidate the guard and all affected
 * strides under exclusive ownership immediately before opening the target.
 * The D in a marked 0x0085 body describes the new upload. Refuse member
 * indexes and protect multi-pass image ranges, including during ordinary
 * uploads.
 * Reserve all required raw strides in the same store.
 *
 * start_cmd and start_body are the ordinary Direct 0x0070 empty or
 * four-byte size-only form, the ten-byte full-frame PIPE 0x0080 body,
 * or the marked 0x0085 nine- or thirteen-byte body with H equal to slot.
 * An unknown start_cmd or a well-formed partial 0x0080 body gives
 * UNSUPPORTED. A 0x0085 body with at least its five fixed bytes and
 * STORE_ONLY clear gives UNSUPPORTED without parsing its live suffix.
 * Other known START bodies with invalid flags, missing fields or a wrong
 * length give MALFORMED, including inline pixels on a qualified form. Run the
 * corresponding START's other applicable validation and transport rules
 * within qualified admission. Return its normal ACK data (its bytes
 * after [00][cmd_lo]) only inside the WRITE_START ACK. Admission
 * failures never synthesize a legacy START reply.
 *
 * Following acceptance, use only that transfer family's existing DATA,
 * END and completion framing (0x0071/0x0072 for Direct or Drive,
 * 0x0081/0x0082 for PIPE; 0x73/0x74 completion). Bind the reference,
 * exact operation and requester through commit. The requester is the
 * owner session, or the connection while its authorization lasts; if
 * it ends before END acceptance, publish nothing. Loss of continuity aborts
 * safely and cannot authorize reopening elsewhere. Accept no replacement
 * START on the owning connection while the qualified transfer can still
 * receive DATA. Another origin cannot replace the qualified transfer.
 * Serialize accepted END and verification across owners.
 * Existing completion replies describe this store, never the panel.
 * An unconfirmed START requires disconnect and fresh discovery before
 * another upload. No retry or legacy fallback on timeout or refusal.
 * On unknown outcome, inspect the original qualified store first.
 *
 * Legacy 0x0047..0x004D and the existing transfer/action formats keep
 * their legacy source and refusal behavior, with the OWNERSHIP rule of
 * the image-store family banner for an adopted store. An absent active SD does
 * not redirect legacy access to raw. In particular, legacy erase-all
 * affects only the legacy source. Qualified operations do not change
 * action source selection. Existing compatible image layouts remain
 * readable on older firmware, subject to SECTION 12 downgrade limits.
 * Older firmware does not enforce qualified ownership.
 * Resolve recovery before downgrade. Older hosts can continue using
 * the legacy view (including guarded uploads to compatible, unadopted
 * legacy media). A host MUST NOT translate failed qualified mutations
 * into legacy mutations.
 *
 * 13.4 FACTORY RESET
 *
 * Factory reset uses trusted physical authorization independently of BLE
 * ownership. It erases only fixed raw stores. It never touches removable
 * media: it writes and deletes nothing on a card, so a card keeps its
 * /OD/NNN.ODF files and /OD/OWNER.ODM and reads adopted again on this
 * device. The fixed-store loop below is the image-store step (R5a) of
 * stage 3, ERASE_REST, of the SEC2 factory-reset marker (OS2R;
 * Firmware_Unified docs/FACTORY_RESET.md sections 5.2 and 5.3), and runs
 * before the config erase. It replaces that step's image-specific rules:
 * no SD slot deletion, no image attempt counting or warning draw, and no
 * resume past R5a on a recorded image outcome. A reset resumed in stage
 * 3 repeats the loop while the store configuration is still present.
 * This section adds no attempt counter or reset identifier, and the
 * device keeps no store inventory, per-store outcome or report.
 *
 * On every attempt, holding store ownership, take each configured fixed
 * raw store in turn. Under ownership re-prove its medium identity,
 * approved bounds and continuity as for INITIALIZE (13.2), and stop work
 * on it at any loss of them; a store that fails the proof is not touched
 * in this attempt. Erase the format sector and verify that it reads FF in
 * all 4096 bytes, which removes the layout and every mark. Then erase and
 * verify every other sector of the image region. The reset programs
 * nothing: a sector whose erase or verification fails is left as it is
 * and the loop moves on.
 *
 * The reset then finishes and clears config and credentials whatever the
 * store outcome, also when a hardware fault prevents erasing a format
 * sector; such a store can keep its earlier layout, mark and images.
 * Afterwards INFO reports every store from its bytes and offers
 * INITIALIZE, with SCRUB, where 13.2 allows. Unclaim alone erases nothing
 * and removes no mark.
 *
 * 13.5 OWNERSHIP MARK
 *
 * A store is adopted only through a mark on its own medium. The device
 * keeps no ownership record for any store. Per-location evidence, proof
 * counters and bindings live in RAM and are rebuilt after boot.
 *
 * A mark is OD_STORE_MARK_SIZE bytes. Integers are little-endian.
 *
 *     Offset   Contents
 *     0-3      4F 44 4F 57 (ODOW, OD_STORE_MARK_MAGIC)
 *     4        version, OD_STORE_MARK_VERSION
 *     5        kind: 01 ADOPTED (02 reserved)
 *     6-7      00 00
 *     8-23     device: board identity of the writing device
 *     24-31    nonce: 8 random bytes, not all zero
 *     32-47    medium: live identity of the medium
 *     48-51    bind:u32le, CRC-32 of the layout key
 *     52-59    zero, reserved
 *     60-63    CRC-32 over bytes [0, 60), u32le
 *
 * CRC-32 is the CRC-32/ISO-HDLC of SECTION 12.1. A mark is valid when its
 * magic, version, kind ADOPTED, zero bytes 6-7 and 52-59, nonzero nonce
 * and CRC all check. Every mark written gets a fresh nonce.
 * device is a 16-byte controller identity that survives firmware update,
 * unclaim and factory reset; the target defines it and zero-pads unused
 * bytes. It is not secret. medium is the identity read from the medium at
 * mount: for a raw store the flash part's unique ID and JEDEC ID as the
 * target defines them under SECTION 12.3's identity rules, zero-padded;
 * for SD the 16-byte CID. The layout key is, for a raw store, the 32-byte
 * prefix followed by start:u32le and length:u32le, the image region's
 * byte offset and size on the medium; for SD, capacity in bytes:u64le
 * followed by the FAT volume serial:u32le. The nonce comes from the
 * device's cryptographic random source and names the adopted incarnation
 * for 13.2 continuity and 14.3 retained navigation.
 *
 * A store is adopted when its current mark is valid, names this device,
 * and its medium and bind equal the live identity and the CRC-32 of the
 * live layout key. Anything else reads unadopted: no
 * mark, an invalid or torn mark, another device, another medium or a
 * changed layout. A compatible unadopted layout is READ_ONLY
 * with ADOPT. A mark never makes a store unavailable. Anyone holding the
 * medium can write a mark naming this device and so have it read adopted;
 * on a card this exposes nothing a PC cannot already read or change, and
 * only this firmware writes a fixed part.
 *
 * Raw stores keep marks in pages OD_STORE_MARK_PAGE_FIRST to
 * OD_STORE_MARK_PAGE_LAST of the format sector, each OD_STORE_MARK_PAGE_SIZE
 * bytes at sector offset 256 x page. A mark fills the first 64 bytes of a
 * page; the other 192 stay FF. Each page is programmed once and never
 * rewritten in place. A page holds a mark only when its first 64 bytes
 * are a valid mark and its 192-byte suffix reads FF; a page with any other
 * suffix is dirty and holds none. The current mark is the mark in the
 * highest page that holds one; erased, torn, dirty and invalid pages are
 * skipped. ADOPT programs the lowest
 * erased page above the highest page that is not erased in all 256 bytes,
 * then reads that page back uncached and checks the mark and its FF
 * suffix before the ACK. A cut before the ACK leaves the page erased, torn
 * or holding the complete mark: a complete valid mark reads adopted, the
 * others unadopted, and a later ADOPT follows the same page rule. If page
 * 15 is not erased, ADOPT gives CAPACITY. Every format erases the whole
 * format sector and so removes every mark, including a config-driven
 * format under 12.3. Only INITIALIZE writes a mark as part of a format.
 * Older firmware reads only the 32-byte prefix and ignores the mark pages.
 *
 * A card keeps its mark in OD_STORE_MARK_FILE (/OD/OWNER.ODM), exactly
 * 64 bytes holding one mark; any other length is invalid. It is not an
 * NNN.ODF name, so slot scanners and older readers ignore it. ADOPT, on a
 * guarded mount with the card identified by CID, removes any existing
 * mark file, creates /OD if missing, creates the mark file exclusively,
 * writes, syncs and closes it. Under continuing card ownership it then
 * discards writer, filesystem and disk caches, remounts the same guarded
 * card without device reinitialization, re-reads the mark file read-only
 * and checks its exact length and mark and the card's continuity under
 * SECTION 12.4 before the ACK. A cut before the ACK leaves no file, a torn
 * one or the complete mark: a complete valid mark reads adopted, the
 * others unadopted. ERASE, ERASE_ALL, legacy erase, uploads and factory
 * reset (13.4) never remove the mark.
 * ========================================================================== */

#define OD_STORE_PROTO_MINOR            10u
#define OD_STORE_LIST                   0x01u
#define OD_STORE_INFO                   0x02u
#define OD_STORE_SLOT_LIST              0x03u
#define OD_STORE_SLOT_DETAIL            0x04u
#define OD_STORE_ADOPT                  0x05u
#define OD_STORE_INITIALIZE             0x06u
/* 0x07 reserved. */
#define OD_STORE_WRITE_START            0x08u
#define OD_STORE_DISPLAY                0x09u
#define OD_STORE_ERASE                  0x0Au
#define OD_STORE_ERASE_ALL              0x0Bu
/* 0x0C..0x0E reserved. */
#define OD_STORE_SLIDESHOW_INFO         0x0Fu
#define OD_STORE_SLIDESHOW_CONFIG       0x10u

#define OD_STORE_REF_SIZE               9u
#define OD_STORE_BINDING_SIZE           8u
#define OD_STORE_PAGE_MAX               32u
#define OD_STORE_LIST_END               0xFFu

/* INITIALIZE options bits. Other bits reserved, send zero. */
#define OD_STORE_INITIALIZE_SCRUB       0x01u

/* LIST capability bits. Other bits reserved, send zero. */
#define OD_STORE_CAP_SLIDESHOW          0x0008u
#define OD_STORE_CAP_BINDINGS           0x0010u
#define OD_STORE_CAP_ACTION             0x0020u

/* INFO flags. Other bits reserved, send zero. */
#define OD_STORE_FLAG_LEGACY             0x0001u
#define OD_STORE_FLAG_SLOT_LIST          0x0002u
#define OD_STORE_FLAG_SLOT_DETAIL        0x0004u
#define OD_STORE_FLAG_ADOPT              0x0008u
#define OD_STORE_FLAG_INITIALIZE         0x0010u
#define OD_STORE_FLAG_WRITE_DIRECT       0x0020u
#define OD_STORE_FLAG_WRITE_PIPE         0x0040u
#define OD_STORE_FLAG_WRITE_NAMED        0x0080u
#define OD_STORE_FLAG_DISPLAY            0x0100u
#define OD_STORE_FLAG_ERASE              0x0200u
#define OD_STORE_FLAG_ERASE_ALL          0x0400u
#define OD_STORE_FLAG_ADOPTED            0x0800u

#define OD_STORE_BACKEND_RAW             0x01u
#define OD_STORE_BACKEND_SD              0x02u
#define OD_STORE_LOCATION_UNKNOWN       0x00u
#define OD_STORE_LOCATION_INTERNAL      0x01u
#define OD_STORE_LOCATION_MODULE        0x02u
#define OD_STORE_LOCATION_CARRIER       0x03u
#define OD_STORE_LOCATION_REMOVABLE     0x04u

#define OD_STORE_STATE_ABSENT           0x00u
#define OD_STORE_STATE_BLANK            0x01u
#define OD_STORE_STATE_FOREIGN          0x02u
#define OD_STORE_STATE_INCOMPATIBLE     0x03u
#define OD_STORE_STATE_AVAILABLE        0x04u
#define OD_STORE_STATE_READ_ONLY        0x05u
/* 0x06 reserved. */
#define OD_STORE_STATE_UNKNOWN          0x07u

#define OD_STORE_GUARD_EMPTY            0x00u
#define OD_STORE_GUARD_EXACT            0x01u
#define OD_STORE_GUARD_RESTART          0x02u

/* Ownership mark (13.5). */
#define OD_STORE_MARK_SIZE              64u
#define OD_STORE_MARK_MAGIC             0x574F444Fu /* "ODOW" */
#define OD_STORE_MARK_VERSION           1u
#define OD_STORE_MARK_ADOPTED           0x01u
/* Mark kind 0x02 reserved. */
#define OD_STORE_MARK_PAGE_SIZE         256u
#define OD_STORE_MARK_PAGE_FIRST        1u
#define OD_STORE_MARK_PAGE_LAST         15u
#define OD_STORE_MARK_FILE              "/OD/OWNER.ODM"

/* ==========================================================================
 * SECTION 14 -- ORDERED SLIDESHOW SOURCES (optional, 2.15)
 * ==========================================================================
 *
 * Require qualified store discovery under 13.1, READ_IDENT proto_minor at
 * least OD_SLIDESHOW_PROTO_MINOR, and the applicable LIST capability bit.
 * SLIDESHOW covers both subcommands and the ordered navigation behavior.
 * BINDINGS covers 0xB6 configuration on a build with approved descriptors.
 * ACTION covers qualified slot addressing in the 0xB2 action runner. These
 * bits are independent. Before writing either config feature also require
 * ordinary configuration write support. An imported header or a version
 * report alone establishes none of the three capabilities.
 *
 * 14.1 SOURCE PREFERENCE AND STATUS
 *
 * The prefixes, framing, sealing and MTU rules of 13.1 apply to both
 * subcommands. Multibyte integers are little-endian.
 *
 * SLIDESHOW_INFO      empty -> [mode:1][count:1][ids:count][flags:1]
 *                              [cursor:10] if CURSOR
 *                              [glass:18] if GLASS
 * SLIDESHOW_CONFIG    [mode:1][count:1][ids:count]
 *                  -> [mode:1][count:1][ids:count]
 *
 * Mode LEGACY has count zero and no IDs. It selects the existing default
 * source from SECTION 1, including an absent active legacy SD socket. Mode
 * ORDERED requires 1..OD_SLIDESHOW_SOURCE_MAX distinct configured IDs in
 * playback order. FF is invalid as an ID. A configured but absent or
 * otherwise unavailable store can be selected. The host can compare this
 * list with STORE LIST/INFO to show whether an entry is removed or currently
 * unavailable. INFO returns the persisted preference in its original order,
 * including IDs removed from the current registry.
 *
 * SLIDESHOW_INFO uses ordinary session gates and a coherent snapshot
 * without probing, mounting or accessing media. Other flags are reserved
 * and sent zero. Hosts reject unknown flags in this variable-length reply.
 * Each optional identity starts with [R:9][slot:1]. GLASS adds [D:4][K:4]
 * as in 13.3. For either identity, R uses the nonzero binding that STORE
 * INFO would issue for the same ID and evidence on this connection and
 * session. An identity is unknown if its continuity is unproven or no
 * such binding can be issued from known evidence. Clear its flag and omit
 * its field in that case. Report CURSOR and GLASS independently. A cursor
 * may have advanced on queue acceptance with no confirmed draw. A legacy
 * draw without reportable qualified identity remains a valid legacy
 * operation.
 *
 * SLIDESHOW_CONFIG requires the authorization of 13.2.
 * After authorization, invalid mode, count, length, duplicate IDs or FF
 * produce MALFORMED. After syntax checks return UNSUPPORTED if the capability
 * is absent, UNKNOWN_STORE for an unconfigured ID, CAPACITY if the device
 * cannot store the list, BUSY for incompatible ownership, and MTU if the
 * complete ACK cannot fit. INFO similarly checks its empty request and
 * capability before checking reply budget. Use IO for a failed persistence
 * operation. Refusal leaves the previous preference and playback state
 * unchanged. A lost or unusable reply follows 13.1 recovery.
 *
 * ACK CONFIG only after atomic publication to device-owned persistent
 * metadata and then echo the exact preference. Serialize it against
 * config reload, reset and work using the affected navigation state.
 * An identical CONFIG leaves navigation intact. A changed preference
 * begins a new shuffle round. The device maintains one active navigation
 * state. On a changed ORDERED list keep the cursor and PREV history entries
 * whose qualified identities still belong to the list. Keep their history
 * order. Apply the new source order at the next navigation step.
 *
 * On LEGACY to ORDERED, convert the cursor and each PREV entry only when
 * its original legacy store remains an ordered source and its adopted
 * medium, slot and layout identity can be confirmed. Otherwise discard
 * that entry. Preserve glass evidence only if its qualified identity,
 * including role, D and K, can be proven; glass may be outside the list.
 * On ORDERED to LEGACY keep only cursor, PREV and glass entries proven to
 * belong to the current legacy store and its current medium and layout.
 * Project those entries to the existing legacy representation. In either
 * direction never infer continuity from the slot number or digest alone.
 * An ORDERED list change without a mode change leaves glass evidence intact.
 *
 * A preference belongs to the claim, or to the unclaimed period, in which
 * it was saved. A device without a saved preference for its current one
 * uses LEGACY. So a claimed display uses LEGACY until its owner saves a
 * preference, and unclaiming never restores one saved by an owner or
 * before the claim. A preference saved while unclaimed carries an
 * integrity check but proves no author; never accept it while claimed. Preference storage is independent of the board config
 * blob, image media and the factory-reset stage. Ordinary config
 * write, CONFIG_CLEAR, reboot and media change preserve the preference.
 * A downgraded device uses legacy behavior. On re-upgrade restore a saved
 * preference only if continuity of the claim or unclaimed period that
 * saved it can be proven.
 * Ordinary key rotation under this contract preserves the preference.
 * A removed location remains an unavailable entry and never identifies a
 * different endpoint. Unclaim restores LEGACY as part of the key scrub,
 * keeping images and independent provisioning evidence. Physical factory
 * reset clears the preference when clearing config under 13.4. Enforce
 * these transitions across interrupted writes and reboot.
 *
 * The protocol list ceiling bounds a full CONFIG frame to 13 bytes and
 * a full INFO reply to 42 bytes; neither command is paged. The latter
 * needs ATT MTU 45 plain or 62 sealed. A device may have fewer registered
 * sources or less preference capacity than the protocol ceiling.
 *
 * 14.2 CONFIGURING AN ADDITIONAL BOARD ENDPOINT
 *
 * Config 0xB6 (opendisplay_structs.h) opts into existing board-approved
 * storage descriptors. Each descriptor fixes a stable store ID and physical
 * endpoint (bus, pins, rail, backend and approved image area). A firmware's
 * board documentation or preset catalogue gives the ID and applicable
 * board/variant to configuration writers. READ_IDENT's board name helps
 * identify the catalogue. Firmware verifies the actual variant before using
 * a descriptor; the catalogue or request alone is insufficient. LIST and
 * INFO expose enabled IDs and their backend and location, even when missing.
 * Neither LIST ordering nor an enumeration result assigns IDs. Board
 * catalogues and firmware revisions must never reassign an ID to a
 * different endpoint on the same board variant.
 *
 * Built-in and legacy endpoints are implicit. Where the legacy built-in
 * store or 0x2B SD socket is represented in the registry, use the stable
 * ID for that endpoint, mark only the selected legacy source LEGACY in
 * INFO, and never select a 0xB6 endpoint as the legacy source. An approved
 * shared bus or rail is allowed with independent selects and proven
 * arbitration. Reject duplicate endpoints, ID reuse for a different
 * endpoint, overlapping image regions and conflicting pins or ownership.
 * A 0xB6 packet may add up to one raw endpoint beyond the implicit raw store
 * and up to one SD socket. An active legacy SD configuration already accounts
 * for the one SD socket, so 0xB6 cannot add another. An SD-capable variant is
 * required for an SD binding; a binding-capable BG22 or Telink rejects it.
 *
 * Append 0xB6 after the complete baseline config records, including baseline
 * length-prefixed packets. Keep all baseline FlashConfig bytes, ordering
 * and selection rules. Never encode an additional NOR as a legacy enabled
 * record or add a legacy SD record for a new socket. A length-aware old
 * reader skips 0xB6. A reader that stops on an unknown ID has already read
 * its baseline records. A reader without qualified binding support takes
 * no hardware action on 0xB6.
 *
 * A capable reader checks the entire new binding and its conflicts before
 * applying any part of it, acquiring its pins or inspecting its media.
 * A failed write uses CONFIG_WRITE_FAILED per 4g and preserves the running
 * config. A stored binding that cannot be validated at boot is not applied.
 * Never fall back to another store for a refused or unavailable ID.
 * Enablement permits board-approved read-only inspection only until 13.2
 * authorization and required continuity proof. Removing 0xB6 from a blob,
 * including when a legacy editor drops it, deconfigures only those
 * locations; their media keep their ownership marks.
 * Preserve unrelated bindings byte-for-byte when editing a config.
 * No 0xB6 add, removal or rewrite initializes, erases or reformats media
 * or modifies the owner preference. Apply the existing checked legacy
 * admission rules when baseline configuration changes.
 *
 * 14.3 ACTION ADDRESSING AND NAVIGATION
 *
 * DISPLAY_SLOT and the legacy store opcodes always address the legacy
 * store. DISPLAY_STORE_SLOT (0xB2 effect 8) addresses arg0=store ID and
 * arg1=local slot independently of source order, including in LEGACY mode.
 * A stored action addresses a location and slot, so it can play the current
 * eligible image there. Each execution obtains a current qualified binding
 * for an adopted medium and captures slot, role, D and K at queue admission.
 * It never carries a saved binding forward to distinct media. FF, a slot
 * >= F0, a missing store, failed eligibility or unproven continuity draws
 * nothing with the existing action delay. No fallback. Recheck the queued
 * identity before access under 13.3. The effect is a display step for TIMER
 * and WAKE. It follows rule 11's confirmed payload failure policy for local
 * explicit selection. Old runners treat effect 8 as unsupported under 0xB2
 * rule 3; the remainder of a matched entry still executes as before.
 * A matched TIMER entry containing only this effect draws nothing on such
 * a runner and restarts its period using the existing no-draw path.
 *
 * In LEGACY mode retain the existing unqualified navigation behavior.
 * Accepting DISPLAY_STORE_SLOT or STORE DISPLAY for the current legacy
 * medium has the same cursor and history effect as accepting DISPLAY_SLOT.
 * An accepted draw from another store leaves legacy cursor and history
 * intact. Its refresh clears prior glass evidence on start and can
 * establish qualified glass evidence on success. That image does not
 * suppress a legacy-store candidate.
 * In ORDERED mode NEXT, SHUFFLE and PREV use only configured, eligible
 * sources from the saved list. Skip unavailable stores and require current
 * qualified identity, adoption and playable slot metadata for each candidate.
 * An existing unadopted legacy medium still supports legacy operations as
 * previously specified; it needs the 13.2 adoption before ordered playback.
 * A medium or bus fault, uncertain access or global contention stops the
 * step. No media probing while choosing candidates. Keep the existing
 * eligibility, multi-pass group, preparation, delay and TIMER completion
 * rules (0xB2 rules 10-12), with each reference and failure hint scoped by
 * medium.
 *
 * NEXT walks source order, then ascending local indices, starting after a
 * current cursor in that order. Wrap once and consider the cursor last.
 * Start at the first candidate when the cursor is missing or outside the
 * order. Skip unavailable stores before counting or visiting local slots.
 * Bound a step by the sum of available participating slot counts, including
 * ineligible slots considered within those stores. All sources unavailable
 * means zero slot visits. Use a counter that represents that sum
 * (at least 16 bits for eight 240-slot stores). Exclude the known on-glass
 * image, checking qualified identity as well as slot number.
 *
 * SHUFFLE selects one uniformly random remaining eligible image over all
 * participating stores. Select a uniform rank over the total remaining
 * images and map it across store counts and local candidates, giving each
 * store weight proportional to its remaining count. Preserve the existing
 * tentative round, rollover and skip rules, excluding the image known to
 * be on glass. A failed attempt removes only that candidate from this
 * step, with no committed round until queue acceptance. PREV walks actual
 * accepted qualified history newest first up to the retained depth,
 * skipping stale, ineligible and nonmember entries and the current cursor.
 * On acceptance truncate through the chosen entry; keep the shuffle round.
 *
 * In ORDERED mode an accepted qualified explicit or navigation draw
 * advances the cursor, including an explicit draw outside the saved order.
 * Qualify a legacy DISPLAY_SLOT or CMD_FLASH_DISPLAY whenever the legacy
 * medium is adopted and the qualified image identity can be proven at
 * queue acceptance. If a legacy draw is accepted without a
 * qualified image identity, clear the ordered cursor and glass evidence.
 * Keep existing history and round, and add no history entry for that draw.
 * The next NEXT starts at the first candidate. Successful completion of
 * that unqualified draw leaves qualified glass evidence unknown.
 * Queue refusal or no candidates leaves cursor, history and shuffle round
 * unchanged. Only an accepted SHUFFLE commits its tentative round. A later
 * service failure drops the draw without undoing the queue transition.
 * Successful completion of all passes records glass identity. Clear its
 * evidence under 0xB2 rule 12, applying each slot or store invalidation only
 * to affected references. Do not refresh a sole eligible image whose
 * qualified identity is already known on glass. Failed or dropped work
 * completes the existing TIMER path once and never schedules its own retry.
 *
 * Retained qualified navigation carries the adopted incarnation (the 13.5
 * mark nonce), the location and the slot identity. Never
 * retain a connection-bound wire token as identity. Revalidate proof at
 * access or wake. Scope invalidation to the affected medium and preserve
 * unrelated navigation. A proven unchanged incarnation can retain its
 * history even when another store changes. Erase-all clears the affected
 * store's navigation and glass entries, including after partial failure.
 * Legacy erase-all affects only the legacy store even when other sources
 * continue playing. None of these operations changes source membership.
 * ========================================================================== */

#define OD_SLIDESHOW_PROTO_MINOR         10u
#define OD_SLIDESHOW_SOURCE_MAX          8u
#define OD_SLIDESHOW_MODE_LEGACY         0x00u
#define OD_SLIDESHOW_MODE_ORDERED        0x01u
#define OD_SLIDESHOW_STATUS_CURSOR       0x01u
#define OD_SLIDESHOW_STATUS_GLASS        0x02u

/* ==========================================================================
 * SECTION 15. Direct BLE claim and whole-value SEC_AUTH
 *
 * Protocol 4.0, claim profile 02, suite 01. SEC2 stays at 02. Discovery is
 * independent of READ_IDENT and mDNS 2.10, PIPE, and the specification version.
 * Structures 2.21 and stored credentials are unchanged. CMD_BLE_CLAIM and
 * all BleClaim types, including generated mirrors and field annotations,
 * describe retired 0059 only. Resolve their OD_BLE_CLAIM_* references using
 * SECTION 15 of protocol 3.0 (src/opendisplay_protocol.h at f3072d0).
 * The 4.0 OD_BLE_CLAIM_* constants describe the 005A profile only, including
 * its SEC_STATUS eligibility. Use CMD_BLE_CLAIM_V2 and the layouts below.
 *
 * Upgrade
 *
 * Update both peers for new claims and storage recovery. Old and new claim
 * paths never fall back or draw on an incompatible request. Existing owners
 * keep their keys. Before upgrading firmware verify saved-owner access with a
 * host that sends whole values. Legacy clients must send complete
 * HELLO and FINISH values, declare a receive ceiling of 85–244 bytes and
 * support effective write/notify/MTU of at least 86/85/89 with notifications
 * enabled. Update incompatible clients or transports first. Do not reset or
 * reclaim to upgrade. Claim may remain unavailable even where ordinary login
 * works.
 *
 * Old clients may label wait and eligibility as window and renders left, or
 * interpret CHECKING_STORAGE as locked. Never infer the need for reset from
 * these hints. Update presentation and recovery together.
 *
 * Allocation and framing
 *
 * Wire constants below are hex, sizes, offsets and times decimal. Concatenate
 * fields in order. Reserve 0059 permanently, keep 0055 disabled. Return FF 59
 * sub 11 on each dispatchable retired BLE value, like FF 55 sub 11, absent sub
 * zero, no parsing or state creation. Wrong transport uses 0F. Never infer a
 * claim from these errors. 005A is direct BLE only. Parse and answer it as
 * plaintext even inside a SEC2 session. Never seal, decrypt or consume a
 * session counter for it. Malformed sealed-looking plaintext gets ERROR 01.
 * Dispatchable wrong-transport requests get ERROR 0F. A fresh SUBMIT without a
 * challenge gets ERROR 02. Ignore stale callbacks and late input from retired
 * interactions.
 *
 * One ATT Write Request and one notification per round. Write Response
 * acknowledges transport only. Claim and successful AUTH values are 00 cmd sub
 * 80 body, exact fourth byte and exact length. No splitting,
 * long/Prepare/Execute writes, reassembly, retransmission or continuation
 * state. Before admitting each exchange the display verifies subscription and
 * effective whole-value capacity on that connection, including characteristic,
 * stack and MTU minus three. Require write/notify/MTU at least 101/97/104 for
 * claim through installation and 86/85/89 for ordinary login and recovery.
 * Below them it refuses START with REFUSED 09 and SEC_AUTH with error 11, or
 * closes the link when no reply fits. The host enables notifications first and
 * need not know its limits: many platforms cannot report them. Such a refusal
 * says nothing about the key. Keep every saved credential, do not advance to
 * another and reconnect before trying again. These thresholds do not govern
 * other commands.
 *
 * | 005A sub | Direction | Body at zero-based offsets | Bytes |
 * | 10 START | host | 0 H[12] fresh random, first four bytes are not all zero | 12 |
 * | 90 READY | display | 0 UID[8], 8 fresh D[16], 24 R[4] LE ms, 28 B1[65] | 93 |
 * | 91 REFUSED | display | 0 reason, 1 wait[2] LE seconds | 3 |
 * | 11/12/13 SUBMIT | host | 0 Ai[65], 65 cAi[32] | 97 |
 * | A1/A2/A3 PROOF | display | 0 cBi[32] | 32 |
 * | B1/B2/B3 MISMATCH | display | 0 remaining = 3−i, 1 wait[2] LE seconds, 3 next B[65] only for i < 3 | 68/68/3 |
 * | 9F ERROR | display | 0 offending request sub (zero if absent), 1 terminal reason | 2 |
 *
 * Slash groups encode i = 1,2,3 respectively. Values avoid v1 kinds 01–07 and
 * 81–8C,8F. START selects the entire profile, H alone on wire. No Discover,
 * Accepted, separate IDs, polling, Commit, Receipt, cancel frame, reserved
 * verification or asynchronous events. Reject unknown, inconsistent,
 * misdirected or uncorrelated replies. Host cancellation closes the link.
 *
 * Terminal reasons reuse SEC error meanings in a separate 005A scope. Use 01
 * for malformed constant, length, H or unknown sub, 02 for wrong phase or
 * ordinal, 09 for invalid/equal point or identity after unmasking, 0A for RNG
 * or arithmetic failure, 0F for wrong transport and 12 for draw failure. Reply
 * only to a dispatchable request on a live connection, including before
 * admission. No MISMATCH for these errors. End the affected challenge except
 * for the accepted-writer rule below. Never emit an error on claim expiry.
 *
 * Status and admission
 *
 * Request 00 54, reply exactly 19 bytes. Preserve FF 54 00 err. At offsets 0–2
 * send 00 54 02, 3 state (00 unclaimed, 02 claimed, 03 locked), 4 flags, 5–6
 * wait LE seconds, 7–14 serialized SEC2 UID, 15–16 session lifetime LE seconds,
 * 17 dflags, 18 eligibility. Preserve SESSION_ACTIVE 02, RESET_PENDING 04,
 * LEGACY_SECRETS 08, ROTATION_SUGGESTED 10 and CONFIG_LOCKED 40. Clear claim
 * mode 01 and fresh 20, retired IDENT/MSD hints and dflags fresh 08. Never emit
 * state 01. Preserve panel/reset/legacy dflags 01/02/04.
 *
 * Preserve the existing eight SEC2 UID bytes without conversion across
 * upgrades, status, READY, both proof exchanges and saved credentials
 * (SECURITY_V3 §4.3). This includes the ESP32 zero prefix and BG22 big-endian
 * encoding.
 *
 * Set flags 80 for implemented R13 claim regardless of current eligibility or
 * link capacity. Disabled builds clear it and zero offsets 5–6 and 18. When
 * clear ignore these fields for R13, never infer eligibility or block ordinary
 * owner login solely on missing capability. During uncertain storage such
 * legacy status can expose only LOCKED. With 80 set, decode eligibility first.
 * Status is advisory, never authorizes deletion, admission or proof.
 *
 * On recognizable START check unsupported profile/build or inadequate link
 * first. Send REFUSED 09 with zero wait if possible, otherwise close. Reject
 * malformed supported START as ERROR. For supported valid START and capable
 * status use first match below. REFUSED uses the eligibility number. Apply the
 * same order inside a session. A supported valid START on a definitively
 * claimed device gets REFUSED 03 with zero wait. No debit, reservation, drawing
 * or session teardown on refusal.
 *
 * | Value | Meaning |
 * | 01 | CHECKING_STORAGE, state 03 placeholder. Suspend login, claim and reset advice. Preserve credentials and cursor until later conclusive evaluation. |
 * | 02 | Definitive LOCKED, state 03 |
 * | 03 | CLAIMED, state 02 |
 * | 04 | GENERATION_EXHAUSTED, unclaimed G = 65535 |
 * | 05 | BUSY including incomplete exclusion, cleanup or already used connection |
 * | 06 | Missing configuration |
 * | 07 | Unusable panel |
 * | 08 | RATE_LIMITED |
 * | 00 | Eligible, status only |
 * | 09 | UNSUPPORTED, START refusal only |
 *
 * 04–08 and 00 require state 00. Only 08 carries positive wait in
 * status/refusal. Compute ceil seconds to the later of rolling availability and
 * fixed cooldown, zero if available. Count at most three admissions aged
 * strictly under 600 s, retained through sleep and disconnect, cleared on cold
 * restart. Settle once on durable ownership or definitive failure. Only if
 * three admissions still in that history have all failed at settlement fix
 * cooldown to settlement + 600 s. Never extend on reads. First two mismatches
 * have zero wait. Third settles before encoding actual admission wait even
 * during cleanup. No timed START.
 *
 * Exchange rules
 *
 * Host starts one sleep-inclusive 180000 ms budget on selection before
 * connection, firmware another on admission before drawing. Expiry wins at
 * equality before progress and handoff. No renewal. Keep ordinary SEC2 waits
 * and cap each installation wait and foreground cancellation by the remaining
 * host budget. Fence callbacks on suspension if elapsed sleep is unknown. For
 * known credentials use status first, then ordinary login for claimed or
 * explicit selection for eligible unclaimed. For fresh selection send START
 * directly once unless support already ruled out. Retry connection only before
 * invocation. Correlated unsupported or unknown-command ends selection
 * immediately. Silence consumes remaining time and proves nothing. Disconnect
 * after invocation ends selection. Use a new link for a new selection.
 *
 * Reserve all producers and pin link generation, configuration and G (greatest
 * valid OS2K/OS2S generation including tombstones, default zero). Debit once.
 * Draw a private uniform six-digit code, wait for physical completion and
 * driver retirement, then prepare B1. Immediately before READY enqueue sample R
 * = 180000 minus elapsed ms. Require 1–180000. Freeze accepted R bytes outside
 * the reused buffer for all attempts. Rebuild only on definite rejection after
 * borrow release, resampling R with unchanged B. Never hash a rejected sample.
 * Validate matching profile, full UID against any prior identity, R and
 * canonical B before input. Pin UID otherwise. Preserve any credentials first
 * discovered at READY. Warn against stale glass. R never adjusts either clock.
 *
 * Discard stale link/generation callbacks. Close silently on expiry. Close on
 * interleaving before touching borrowed bytes, preserve accepted storage.
 * Require one outstanding operation and transport release before dispatching
 * immediate follow-up. Check phase, header and exact expected ordinal before
 * copying into the single 128-byte body array. Only a valid SUBMIT envelope
 * entering calculation spends an attempt. Only a wrong confirmation with valid
 * point permits MISMATCH. Wipe failed arithmetic, retain digits/H/D/R for
 * corrections, prepare one fresh B and advance once on accepted retry handoff.
 * Validate remaining, wait, length, ordinal and replacement B before reopening
 * input. No fourth B. Consume challenge before PROOF and retain only candidate
 * and binding. Outside Entry a dispatchable stray SUBMIT returns 02 without
 * debit. Serialize against FINISH acceptance. Before acceptance terminate
 * provisional work and clean up once. After acceptance return only the error,
 * preserving writer and private proof. No repeat write or early proof.
 *
 * Profile 02, suite 01
 *
 * Profile and suite are implicit one-byte constants in the context only. ASCII
 * strings have no terminator. || concatenates raw bytes. F concatenates each
 * argument prefixed by its own unsigned 8-byte LE byte count. SHA is SHA-256,
 * MAC is HMAC-SHA-256. HK(I,info,n) is HKDF-SHA-256 with IKM I, 32 zero salt
 * bytes, raw info and n output bytes. Extract with MAC(salt,I), expand with
 * MAC(PRK,previous || info || one-byte counter) starting empty at 01,
 * concatenate and take first n bytes.
 *
 * Use RFC 9382 §6 P-256 G, order q, distinct M and N as in
 * tests/test_ble_claim_vectors.py. E(P) = 04 || BE32(x) || BE32(y), BE32 is
 * exactly 32 big-endian bytes. Require finite on-curve canonical coordinates
 * below p, reject infinity, equal A and B, identity unmasked or shared points
 * and invalid scalars. Fresh independent uniform x,y in [1,q−1] per attempt by
 * rejection sampling. Display samples uniformly by rejection from 000000
 * through 999999. Password is exactly six ASCII digits including leading
 * zeroes, stripping only an optional middle space.
 *
 * IA = "OD/claim/2/host"
 * IB = "OD/claim/2/display" || UID
 * wide = HK(password, "OD/claim/2/password" || UID || D, 40)
 * w = unsigned_big_endian(wide) mod q                (abort if zero)
 * B = E(yG + wN)                                    (sent first)
 * A = E(xG + wM)
 * K = x(decode(B) − wN) = y(decode(A) − wM)         (matching passwords)
 * TT = F(IA, IB, A, B, E(K), BE32(w))
 * Ke || Ka = SHA(TT)                                (16 + 16)
 * C = F("OD/claim/2/create-owner", IA, IB, 02, 02, 01, UID, H, D, R, i, A, B)
 * AAD = SHA(C)
 * KcA || KcB = HK(Ka, "OD/claim/2/ConfirmationKeys" || AAD, 32)
 * cA = MAC(KcA, TT)
 * cB = MAC(KcB, TT)
 * J = SHA(F(AAD, cA, cB))
 * K_dev = HK(Ke, "OD/claim/2/owner" || J, 16)
 *
 * C constants in order are SEC2 version, profile, suite. i is a single byte
 * 01–03. UID/H/D/R are exact 8/12/16/4 bytes. Split confirmation keys equally
 * in order. Each peer uses its own password and K. Compare full 32-byte
 * confirmations in constant time, host proves first. Display releases cB only
 * after verifying cA. Host verifies cB before deriving and staging the
 * candidate. No commit or receipt derivation. Keep secrets and challenge pixels
 * out of logs, caches and persistent display content.
 *
 * SEC_AUTH and ownership
 *
 * | 0056 sub | Request body | Response body | Bytes |
 * | 01 HELLO | 02, ceiling[1], Qc[64], Nc[16] | dflags[1], Qd[64], Nd[16] | 82/81 |
 * | 02 FINISH | tag_c[16] | tag_d[16], timeout[2] LE seconds | 16/18 |
 *
 * Send decimal 86 for ceiling. Validate 85–244 inclusive then discard. Fresh
 * P-256 keys Q = BE32(x) || BE32(y) without 04, validated before ECDH, fresh
 * random nonces. INSTALL = dflags 10 only on the provisional HELLO response,
 * KEY_LEGACY clear there. Require INSTALL before sending installation FINISH
 * and forbid it for ordinary login and recovery or status. Use pinned READY UID
 * for installation and stored UID otherwise. Preserve SECURITY_V3 §§2,9 exactly
 * for the cryptographic calculation.
 *
 * Ta = "OD2/auth" || 02 || dflags || UID || Qc || Qd || Nc || Nd   (178 bytes)
 * Dk(k,label,t) = AES128-CMAC(k, 01 || label || 00 || t || 00 80)
 * K_ext = Dk(K_dev,"OD2/k-ext",UID)
 * PRK = AES128-CMAC(K_ext, BE32(ECDH shared x))
 * tag_c = Dk(PRK,"OD2/auth-c",Ta)
 * tag_d = Dk(PRK,"OD2/auth-d",Ta)
 *
 * Bind exact received dflags in both proofs. Preserve OD2/h2d, OD2/d2h and
 * OD2/sid via Dk(PRK,label,Ta), session lifetime, counters, replay and sealed
 * transfers.
 *
 * Keep FF 56 sub err (absent sub zero). Use 01 malformed including split, bad
 * ceiling or version, 02 bad state, 03 rate limited, 06 unclaimed ordinary
 * login, 07 wrong proof, 08 expired pending, 09 bad point, 0A crypto, 0B
 * storage, 0C busy, 0E locked, 0F wrong transport. Use 11 unsupported
 * whole-value link if reply possible, else close. Malformed current input
 * retires affected pending state. No partial retention. Keep ordinary ten-event
 * rolling 60 s limiter including well-formed HELLOs even when busy and failed
 * proofs. Rate refusal precedes busy and does not count. Only the one
 * owning-link provisional HELLO bypasses that admission and claim busy.
 * Duplicate provisional HELLO after reply gets BUSY preserving pending
 * transcript and expiry. FINISH without a pending HELLO gets BAD_STATE. While
 * pending, FINISH more than 30 seconds after the HELLO reply gets EXPIRED.
 * Before installation acceptance the earlier pending or claim expiry governs.
 * Ordinary stall compensation cannot extend the claim. Claim expiry suppresses
 * even errors.
 *
 * Before HELLO durably stage and read back by UID and H || D (28 bytes). At
 * serialized installation FINISH acceptance verify the client tag in constant
 * time against the unexpired pending handshake and require elapsed time since
 * admission below 180000 ms. Recheck the intact exclusive reservation, same
 * live link and transaction generations, unchanged configuration revision,
 * unclaimed state, unchanged G below 65535, no pending reset and no other
 * writer. Never rerun START admission or charge another attempt. Consume
 * authorization once, end pending expiry and revoke queued privileges. Write
 * one atomic 28-byte claimed OS2K at G+1. Preserve writer through disconnect,
 * reset and expiry. Follow Firmware_Unified docs/BLE_CLAIM_SEC2_SPEC.md R13,
 * Recovery decision table, including rollback and migration. Require
 * quiescence, independent durable CRC/origin/generation/key match and all
 * required reads before activation and release of tag_d. A different durable
 * owner remains authoritative and gets no installation reply. Inconclusive
 * evidence blocks access and reset. If disconnect, reset or expiry wins before
 * resolution, suppress the reply, abandon the provisional session, close the
 * affected link and leave the writer and ownership decision to the existing
 * evaluator. Late resolution cannot revive a reply. Never repeat the write.
 *
 * On conclusive installation storage failure while the reply is still live,
 * return SEC_AUTH FINISH STORAGE_ERROR (FF 56 02 0B) without a success proof or
 * session. Inconclusive evidence stays with the existing evaluator. No
 * plaintext installation error establishes whether a write landed. Exclude
 * installation from the generic “previous state kept” comment on 0B.
 *
 * Serialize final enqueue and retries against disconnect, reset and claim
 * expiry. Retry only definite nonacceptance after release while live. On loss
 * of authorization or indeterminate enqueue abandon unsent proof, invalidate
 * session and close. Accepted enqueue is handoff even through later drain.
 * Retire firmware deadline at handoff or abandonment, start cleanup once,
 * preserve borrows and defer secondary repairs until then. Resolve ownership
 * before queued reset, ahead of deferred repairs. Ordinary session clock runs
 * from handoff of the success proof, conflicting commands get sealed BUSY
 * during restoration.
 *
 * Serialize cancellation with host FINISH invocation. From invocation assume
 * possible delivery even on error. Never resend. Only timely complete verified
 * reply and atomic durable promotion with readback permit success. Replace
 * active credential, remove only matching pending and clear pass under UID lock
 * with operation and revision checks. After possible delivery without verified
 * promotion within the host deadline, close the link, report Ownership
 * unconfirmed and retain the credential for ordinary recovery. On claimed
 * reconnect resume frozen pass or try active then newest pending, persisting
 * cursor. Only correlated ordinary FINISH AUTH_FAILED advances automatically.
 * Pause on ambiguity, permit one explicit next if correlation unavailable. No
 * eviction, polling or automatic fresh pass after exhaustion.
 * ========================================================================== */
#define OD_BLE_CLAIM_VERSION                      2u
#define OD_BLE_CLAIM_SUITE                        1u
#define OD_BLE_CLAIM_HEADER_LEN                   4u
#define OD_BLE_CLAIM_WRITE_MIN                    101u
#define OD_BLE_CLAIM_NOTIFY_MIN                   97u
#define OD_BLE_CLAIM_MTU_MIN                      104u
#define OD_BLE_CLAIM_TRANSACTION_ID_LEN           28u
#define OD_BLE_CLAIM_ATTEMPTS                     3u
#define OD_BLE_CLAIM_DEADLINE_MS                  180000u

#define OD_BLE_CLAIM_KIND_START                   0x10u
#define OD_BLE_CLAIM_KIND_READY                   0x90u
#define OD_BLE_CLAIM_KIND_REFUSED                 0x91u
#define OD_BLE_CLAIM_KIND_SUBMIT_1                0x11u
#define OD_BLE_CLAIM_KIND_SUBMIT_2                0x12u
#define OD_BLE_CLAIM_KIND_SUBMIT_3                0x13u
#define OD_BLE_CLAIM_KIND_PROOF_1                 0xA1u
#define OD_BLE_CLAIM_KIND_PROOF_2                 0xA2u
#define OD_BLE_CLAIM_KIND_PROOF_3                 0xA3u
#define OD_BLE_CLAIM_KIND_MISMATCH_1              0xB1u
#define OD_BLE_CLAIM_KIND_MISMATCH_2              0xB2u
#define OD_BLE_CLAIM_KIND_MISMATCH_3              0xB3u
#define OD_BLE_CLAIM_KIND_ERROR                   0x9Fu

/* Body lengths exclude the four-byte header. */
#define OD_BLE_CLAIM_START_LEN                    12u
#define OD_BLE_CLAIM_READY_LEN                    93u
#define OD_BLE_CLAIM_REFUSED_LEN                  3u
#define OD_BLE_CLAIM_SUBMIT_LEN                   97u
#define OD_BLE_CLAIM_PROOF_LEN                    32u
#define OD_BLE_CLAIM_MISMATCH_RETRY_LEN           68u
#define OD_BLE_CLAIM_MISMATCH_FINAL_LEN           3u
#define OD_BLE_CLAIM_ERROR_LEN                    2u

#define OD_BLE_CLAIM_REASON_ELIGIBLE              0x00u
#define OD_BLE_CLAIM_REASON_CHECKING_STORAGE      0x01u
#define OD_BLE_CLAIM_REASON_LOCKED                0x02u
#define OD_BLE_CLAIM_REASON_CLAIMED               0x03u
#define OD_BLE_CLAIM_REASON_GENERATION_EXHAUSTED  0x04u
#define OD_BLE_CLAIM_REASON_BUSY                  0x05u
#define OD_BLE_CLAIM_REASON_CONFIGURE             0x06u
#define OD_BLE_CLAIM_REASON_UNUSABLE              0x07u
#define OD_BLE_CLAIM_REASON_RATE_LIMITED          0x08u
#define OD_BLE_CLAIM_REASON_UNSUPPORTED           0x09u

#define OD_BLE_CLAIM_ERROR_MALFORMED              0x01u
#define OD_BLE_CLAIM_ERROR_STATE                  0x02u
#define OD_BLE_CLAIM_ERROR_BAD_POINT              0x09u
#define OD_BLE_CLAIM_ERROR_CRYPTO                 0x0Au
#define OD_BLE_CLAIM_ERROR_TRANSPORT              0x0Fu
#define OD_BLE_CLAIM_ERROR_DRAW                   0x12u

#endif /* OPENDISPLAY_PROTOCOL_H */
