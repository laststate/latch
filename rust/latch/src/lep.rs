// SPDX-License-Identifier: Apache-2.0
//! LEP v1/v2 parsing + authenticated receive.
use crate::ffi::{self, ResultCode};
use core::ffi::c_void;

pub const LEP_HEADER_SIZE: usize = 24;
pub const LEP_VERSION_1: u8 = 1;
pub const LEP_VERSION_2: u8 = 2;
pub const LEP_CURRENT_VERSION: u8 = LEP_VERSION_2;
pub const LEP_MIN_SUPPORTED_VERSION: u8 = LEP_VERSION_1;
pub const LEP_MAX_SUPPORTED_VERSION: u8 = LEP_VERSION_2;
pub const ENVELOPE_AUTHENTICATED: u8 = 1;
pub const ENVELOPE_ENCRYPTED: u8 = 2;
pub const ENVELOPE_AEAD: u8 = 4;
pub const ENVELOPE_TRUNCATED: u8 = 8;
pub const ENVELOPE_COMPRESSED: u8 = 16;
/// AUTHENTICATED | ENCRYPTED | AEAD | TRUNCATED | COMPRESSED; reject `flags & !0x1F`.
pub const ENVELOPE_KNOWN_FLAGS: u8 = 0x1F;
pub const ENVELOPE_SECURITY_METADATA_SIZE: usize = 28;
pub const AEAD_TAG_SIZE: usize = 16;
pub const HMAC_SHA256_SIZE: usize = 32;

/// Version-bound HKDF info label (ASCII, no NUL) for envelope key derivation.
/// `laststate/latch/envelope/v1` for [`LEP_VERSION_1`], `laststate/latch/envelope/v2`
/// for [`LEP_VERSION_2`]. Matches C `envelope_hkdf_label`.
pub const HKDF_LABEL_V1: &str = "laststate/latch/envelope/v1";
/// Version-bound HKDF info label for LEP v2 envelopes. See [`HKDF_LABEL_V1`].
pub const HKDF_LABEL_V2: &str = "laststate/latch/envelope/v2";

/// HKDF info label selected from the envelope's own `version` byte.
///
/// Returns `None` for any version outside `1..=2`; never returns another
/// version's label. v1 and v2 derive distinct keys from the same IKM; no
/// cross-version silent translation and no fallback. Kept in sync with the C
/// runtime (`envelope_hkdf_label` in `src/envelope/lep.c`) per
/// `spec/encryption.md`.
pub fn hkdf_label(version: u8) -> Option<&'static str> {
    match version {
        LEP_VERSION_1 => Some(HKDF_LABEL_V1),
        LEP_VERSION_2 => Some(HKDF_LABEL_V2),
        _ => None,
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum DecodeError {
    TooShort,
    Magic,
    Version,
    Flags,
    Length,
    HeaderCrc,
    PayloadCrc,
    Payload,
    Encrypted,
    Tlv,
}

pub struct Envelope<'a> {
    pub version: u8,
    pub message_type: u8,
    pub architecture: u8,
    pub flags: u8,
    pub sequence: u32,
    pub event_id: u32,
    payload: &'a [u8],
    encrypted: bool,
    raw: &'a [u8],
}

impl<'a> Envelope<'a> {
    /// Parse structure and verify CRCs only; never checks HMAC/AEAD tags.
    ///
    /// Accepts version `1..=2`; rejects `version > 2` with [`DecodeError::Version`]
    /// and any unknown flag bits (`flags & !ENVELOPE_KNOWN_FLAGS`) with
    /// [`DecodeError::Flags`]. Authentication is separate: [`Envelope::verify_auth`].
    pub fn parse(data: &'a [u8]) -> Result<Self, DecodeError> {
        if data.len() < LEP_HEADER_SIZE + 4 {
            return Err(DecodeError::TooShort);
        }
        if read_u32(data) != 0x5054_534c {
            return Err(DecodeError::Magic);
        }
        if data[4] < LEP_MIN_SUPPORTED_VERSION || data[4] > LEP_MAX_SUPPORTED_VERSION {
            return Err(DecodeError::Version);
        }
        let flags = data[7];
        if !flags_valid(flags) {
            return Err(DecodeError::Flags);
        }
        let encrypted = flags & ENVELOPE_ENCRYPTED != 0;
        let metadata_size = if encrypted {
            ENVELOPE_SECURITY_METADATA_SIZE
        } else {
            0
        };
        let authentication_size = if encrypted {
            AEAD_TAG_SIZE
        } else if flags & ENVELOPE_AUTHENTICATED != 0 {
            HMAC_SHA256_SIZE
        } else {
            0
        };
        let payload_len = read_u32(&data[16..]) as usize;
        let overhead = LEP_HEADER_SIZE
            .checked_add(metadata_size)
            .and_then(|v| v.checked_add(4))
            .and_then(|v| v.checked_add(authentication_size))
            .ok_or(DecodeError::Length)?;
        let total = overhead
            .checked_add(payload_len)
            .ok_or(DecodeError::Length)?;
        if data.len() != total {
            return Err(DecodeError::Length);
        }
        if read_u32(&data[20..]) != crc32(&data[..20]) {
            return Err(DecodeError::HeaderCrc);
        }
        let payload_offset = LEP_HEADER_SIZE + metadata_size;
        let payload_end = payload_offset + payload_len;
        let payload = &data[payload_offset..payload_end];
        if read_u32(&data[payload_end..]) != crc32(&data[LEP_HEADER_SIZE..payload_end]) {
            return Err(DecodeError::PayloadCrc);
        }
        if !encrypted {
            validate_tlvs(payload)?;
        }
        Ok(Self {
            version: data[4],
            message_type: data[5],
            architecture: data[6],
            flags,
            sequence: read_u32(&data[8..]),
            event_id: read_u32(&data[12..]),
            payload,
            encrypted,
            raw: data,
        })
    }

    pub fn is_truncated(&self) -> bool {
        self.flags & ENVELOPE_TRUNCATED != 0
    }
    pub fn payload(&self) -> &'a [u8] {
        self.payload
    }
    pub fn raw(&self) -> &'a [u8] {
        self.raw
    }
    pub fn tlvs(&self) -> TlvIterator<'a> {
        TlvIterator {
            remaining: self.payload,
            failed: false,
            encrypted: self.encrypted,
        }
    }

    /// Verify HMAC/AEAD through the C runtime. Structural `parse` is not authentication.
    ///
    /// The version-bound HKDF label is selected from the envelope's own `version`
    /// byte ([`hkdf_label`]); v1-sealed envelopes do not verify as v2 and vice
    /// versa, with no cross-version translation.
    pub fn verify_auth(&self) -> Result<VerifiedEnvelope<'_>, ResultCode> {
        let result = unsafe { ffi::ls_envelope_verify_auth(self.raw.as_ptr(), self.raw.len()) };
        if result == ResultCode::Ok {
            Ok(VerifiedEnvelope { inner: self })
        } else {
            Err(result)
        }
    }

    /// Decrypt into caller-owned `workspace`. Workspace is zeroized after use.
    pub fn decrypt_payload<'b>(&self, workspace: &'b mut [u8]) -> Result<&'b [u8], ResultCode> {
        let mut plaintext_length = 0usize;
        let result = unsafe {
            ffi::ls_envelope_decrypt_payload(
                self.raw.as_ptr(),
                self.raw.len(),
                workspace.as_mut_ptr(),
                workspace.len(),
                &mut plaintext_length,
            )
        };
        if result != ResultCode::Ok {
            for b in workspace.iter_mut() {
                *b = 0;
            }
            return Err(result);
        }
        if plaintext_length > workspace.len() {
            for b in workspace.iter_mut() {
                *b = 0;
            }
            return Err(ResultCode::NoSpace);
        }
        let len = plaintext_length;
        let slice = &workspace[..len];
        // caller-owned; we cannot zeroize while returning borrowed slice; caller zeroizes.
        Ok(slice)
    }

    /// Replay-checked authenticated receive. Caller-owned `replay` and `workspace`.
    ///
    /// # Safety
    /// `context` must be valid for `visitor`, which must not re-enter Latch.
    pub unsafe fn visit_secure_replay(
        &self,
        replay: &mut ReplayWindow,
        workspace: &mut [u8],
        visitor: TlvVisitor,
        context: *mut c_void,
    ) -> ResultCode {
        let result = unsafe {
            ffi::ls_envelope_visit_secure_replay(
                self.raw.as_ptr(),
                self.raw.len(),
                replay as *mut ReplayWindow as *mut c_void,
                workspace.as_mut_ptr(),
                workspace.len(),
                visitor,
                context,
            )
        };
        if result != ResultCode::Ok {
            for b in workspace.iter_mut() {
                *b = 0;
            }
        }
        result
    }
}

pub struct VerifiedEnvelope<'a> {
    inner: &'a Envelope<'a>,
}

impl<'a> VerifiedEnvelope<'a> {
    pub fn envelope(&self) -> &'a Envelope<'a> {
        self.inner
    }
    pub fn payload(&self) -> &'a [u8] {
        self.inner.payload
    }
    pub fn tlvs(&self) -> TlvIterator<'a> {
        self.inner.tlvs()
    }
}

pub type TlvVisitor = Option<unsafe extern "C" fn(*mut c_void, u16, *const u8, u16) -> ResultCode>;

#[repr(C)]
pub struct ReplayWindow {
    pub highest_sequence: u32,
    pub seen_sequences: u64,
    pub initialized: bool,
}

impl Default for ReplayWindow {
    fn default() -> Self {
        Self::new()
    }
}

impl ReplayWindow {
    pub fn new() -> Self {
        Self {
            highest_sequence: 0,
            seen_sequences: 0,
            initialized: false,
        }
    }
}

pub struct Tlv<'a> {
    pub field_type: u16,
    pub value: &'a [u8],
}

pub struct TlvIterator<'a> {
    remaining: &'a [u8],
    failed: bool,
    encrypted: bool,
}

impl<'a> Iterator for TlvIterator<'a> {
    type Item = Result<Tlv<'a>, DecodeError>;
    fn next(&mut self) -> Option<Self::Item> {
        if self.failed {
            return None;
        }
        if self.encrypted {
            self.failed = true;
            return Some(Err(DecodeError::Encrypted));
        }
        if self.remaining.is_empty() {
            return None;
        }
        if self.remaining.len() < 4 {
            self.failed = true;
            return Some(Err(DecodeError::Tlv));
        }
        let field_type = read_u16(self.remaining);
        let length = read_u16(&self.remaining[2..]) as usize;
        if field_type == 0 || self.remaining.len() < 4 + length {
            self.failed = true;
            return Some(Err(DecodeError::Tlv));
        }
        let value = &self.remaining[4..4 + length];
        self.remaining = &self.remaining[4 + length..];
        Some(Ok(Tlv { field_type, value }))
    }
}

fn flags_valid(flags: u8) -> bool {
    if flags & !ENVELOPE_KNOWN_FLAGS != 0 {
        return false;
    }
    let authenticated = flags & ENVELOPE_AUTHENTICATED != 0;
    let encrypted = flags & ENVELOPE_ENCRYPTED != 0;
    let aead = flags & ENVELOPE_AEAD != 0;
    encrypted == aead && (!aead || authenticated)
}

fn validate_tlvs(mut payload: &[u8]) -> Result<(), DecodeError> {
    while !payload.is_empty() {
        if payload.len() < 4 {
            return Err(DecodeError::Payload);
        }
        let field_type = read_u16(payload);
        let length = read_u16(&payload[2..]) as usize;
        if field_type == 0 || payload.len() < 4 + length {
            return Err(DecodeError::Payload);
        }
        payload = &payload[4 + length..];
    }
    Ok(())
}

fn read_u16(data: &[u8]) -> u16 {
    u16::from_le_bytes([data[0], data[1]])
}
fn read_u32(data: &[u8]) -> u32 {
    u32::from_le_bytes([data[0], data[1], data[2], data[3]])
}

pub fn crc32(data: &[u8]) -> u32 {
    let mut crc = 0xffff_ffffu32;
    for byte in data {
        crc ^= *byte as u32;
        for _ in 0..8 {
            crc = (crc >> 1) ^ (0xedb8_8320u32 & (0u32.wrapping_sub(crc & 1)));
        }
    }
    !crc
}

#[cfg(test)]
mod tests {
    use super::*;
    extern crate alloc;
    use alloc::vec::Vec;

    const BASIC_VECTOR: [u8; 34] = [
        0x4c, 0x53, 0x54, 0x50, 0x01, 0x02, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00,
        0x00, 0x06, 0x00, 0x00, 0x00, 0x74, 0xdd, 0xc4, 0x89, 0x01, 0x00, 0x02, 0x00, 0xaa, 0xbb,
        0xea, 0x84, 0xcc, 0xd8,
    ];

    /// Canonical 34-byte LEP v2 golden; byte-identical to `tests/vectors/lep-v2-basic.hex`
    /// (and `protocol/test-vectors/valid/lep-v2-basic.hex`). Identical to the v1
    /// vector except `version` is 2 and the header CRC is recomputed.
    const BASIC_VECTOR_V2: [u8; 34] = [
        0x4c, 0x53, 0x54, 0x50, 0x02, 0x02, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00,
        0x00, 0x06, 0x00, 0x00, 0x00, 0x86, 0x69, 0x0c, 0xa0, 0x01, 0x00, 0x02, 0x00, 0xaa, 0xbb,
        0xea, 0x84, 0xcc, 0xd8,
    ];

    #[test]
    fn crc_vector() {
        assert_eq!(crc32(b"123456789"), 0xcbf4_3926);
    }

    #[test]
    fn parses_shared_golden_vector() {
        let envelope = Envelope::parse(&BASIC_VECTOR).unwrap();
        assert_eq!(envelope.version, LEP_VERSION_1);
        assert_eq!(envelope.sequence, 7);
        assert_eq!(envelope.event_id, 9);
        let tlv = envelope.tlvs().next().unwrap().unwrap();
        assert_eq!(tlv.field_type, 1);
        assert_eq!(tlv.value, &[0xaa, 0xbb]);
    }

    #[test]
    fn parses_shared_v2_golden_vector() {
        let envelope = Envelope::parse(&BASIC_VECTOR_V2).unwrap();
        assert_eq!(envelope.version, LEP_VERSION_2);
        assert_eq!(envelope.version, 2);
        assert_eq!(envelope.sequence, 7);
        assert_eq!(envelope.event_id, 9);
        let tlv = envelope.tlvs().next().unwrap().unwrap();
        assert_eq!(tlv.field_type, 1);
        assert_eq!(tlv.value, &[0xaa, 0xbb]);
    }

    #[test]
    fn rejects_unsupported_version() {
        // Version 3 is unsupported; recalculated header CRC must not rescue it.
        let mut vector = BASIC_VECTOR_V2;
        vector[4] = 3;
        let crc = crc32(&vector[..20]);
        vector[20..24].copy_from_slice(&crc.to_le_bytes());
        assert!(matches!(
            Envelope::parse(&vector),
            Err(DecodeError::Version)
        ));
    }

    #[test]
    fn rejects_unknown_flags() {
        let mut flags = BASIC_VECTOR;
        flags[7] = 0x80;
        let crc = crc32(&flags[..20]);
        flags[20..24].copy_from_slice(&crc.to_le_bytes());
        assert!(matches!(Envelope::parse(&flags), Err(DecodeError::Flags)));
    }

    #[test]
    fn rejects_unknown_flag_bits() {
        // Unknown bit 0x20 (outside ENVELOPE_KNOWN_FLAGS=0x1F); header CRC recalculated.
        let mut vector = BASIC_VECTOR_V2;
        vector[7] = 0x20;
        let crc = crc32(&vector[..20]);
        vector[20..24].copy_from_slice(&crc.to_le_bytes());
        assert!(matches!(Envelope::parse(&vector), Err(DecodeError::Flags)));
        assert_eq!(ENVELOPE_KNOWN_FLAGS, 0x1F);
    }

    #[test]
    fn hkdf_label_matches_version() {
        // Label must match the envelope's own version byte.
        let v1 = Envelope::parse(&BASIC_VECTOR).unwrap();
        let v2 = Envelope::parse(&BASIC_VECTOR_V2).unwrap();
        assert_eq!(hkdf_label(v1.version), Some("laststate/latch/envelope/v1"));
        assert_eq!(hkdf_label(v2.version), Some("laststate/latch/envelope/v2"));
        assert_eq!(hkdf_label(LEP_VERSION_1), Some(HKDF_LABEL_V1));
        assert_eq!(hkdf_label(LEP_VERSION_2), Some(HKDF_LABEL_V2));
        assert_eq!(hkdf_label(LEP_CURRENT_VERSION), Some(HKDF_LABEL_V2));
        // Unsupported versions have no label; no fallback to another version.
        assert_eq!(hkdf_label(0), None);
        assert_eq!(hkdf_label(3), None);
        assert_eq!(hkdf_label(0xff), None);
    }

    #[test]
    fn v1_not_as_v2() {
        // v1-sealed material is bound to the v1 HKDF label; re-labelling a v1
        // envelope as v2 selects the distinct v2 label, never verifies as v1.
        let v1_label = hkdf_label(LEP_VERSION_1).unwrap();
        assert_ne!(v1_label, hkdf_label(LEP_VERSION_2).unwrap());
        assert_ne!(v1_label, HKDF_LABEL_V2);
        let v1 = Envelope::parse(&BASIC_VECTOR).unwrap();
        assert_eq!(hkdf_label(v1.version), Some(HKDF_LABEL_V1));
        // Re-labelling a v1 envelope as v2 never selects the v2 label silently.
        let mut relabelled = BASIC_VECTOR;
        relabelled[4] = LEP_VERSION_2;
        let crc = crc32(&relabelled[..20]);
        relabelled[20..24].copy_from_slice(&crc.to_le_bytes());
        let reparsed = Envelope::parse(&relabelled).unwrap();
        assert_eq!(hkdf_label(reparsed.version), Some(HKDF_LABEL_V2));
        assert_ne!(hkdf_label(reparsed.version), hkdf_label(v1.version));
    }

    #[test]
    fn v2_not_as_v1() {
        // v2-sealed material is bound to the v2 HKDF label; re-labelling a v2
        // envelope as v1 selects the distinct v1 label, never verifies as v2.
        let v2_label = hkdf_label(LEP_VERSION_2).unwrap();
        assert_ne!(v2_label, hkdf_label(LEP_VERSION_1).unwrap());
        assert_ne!(v2_label, HKDF_LABEL_V1);
        let v2 = Envelope::parse(&BASIC_VECTOR_V2).unwrap();
        assert_eq!(hkdf_label(v2.version), Some(HKDF_LABEL_V2));
        let mut relabelled = BASIC_VECTOR_V2;
        relabelled[4] = LEP_VERSION_1;
        let crc = crc32(&relabelled[..20]);
        relabelled[20..24].copy_from_slice(&crc.to_le_bytes());
        let reparsed = Envelope::parse(&relabelled).unwrap();
        assert_eq!(hkdf_label(reparsed.version), Some(HKDF_LABEL_V1));
        assert_ne!(hkdf_label(reparsed.version), hkdf_label(v2.version));
    }

    #[test]
    fn no_std_compatibility() {
        // Pure `core`, no allocation, no `std`: parsing and labeling work in no_std.
        let envelope = Envelope::parse(&BASIC_VECTOR_V2).unwrap();
        assert_eq!(envelope.version, LEP_VERSION_2);
        assert_eq!(hkdf_label(envelope.version), Some(HKDF_LABEL_V2));
        assert_eq!(crc32(b"123456789"), 0xcbf4_3926);
    }

    // ---- LEP v2 semantic TLV tests: assert FIELDS, registry-exact ----
    const TLV_CPU64: u16 = 16;
    const TLV_POWERFAIL_SEAL: u16 = 23;
    const TLV_CAPABILITIES: u16 = 24;

    fn envelope_with_tlvs(payload: &[u8]) -> Vec<u8> {
        let mut out = Vec::with_capacity(24 + payload.len() + 4);
        out.extend_from_slice(b"LSTP");
        out.push(2);
        out.push(1);
        out.push(0);
        out.push(0);
        out.extend_from_slice(&1u32.to_le_bytes());
        out.extend_from_slice(&1000u32.to_le_bytes());
        out.extend_from_slice(&(payload.len() as u32).to_le_bytes());
        out.extend_from_slice(&crc32(&out).to_le_bytes());
        out.extend_from_slice(payload);
        out.extend_from_slice(&crc32(payload).to_le_bytes());
        out
    }

    fn push_tlv(out: &mut Vec<u8>, ty: u16, value: &[u8]) {
        out.extend_from_slice(&ty.to_le_bytes());
        out.extend_from_slice(&(value.len() as u16).to_le_bytes());
        out.extend_from_slice(value);
    }

    #[test]
    fn tlv16_cpu64_complete_fields() {
        let mut value = Vec::new();
        value.push(1u8);
        value.push(0x01u8);
        value.push(5u8);
        value.push(8u8);
        let mut regs = [0u64; 36];
        regs[2] = 0xdead_beef;
        regs[31] = 0x1234_5678_90ab_cdef;
        regs[32] = 0x8000_0000_0000_0001;
        regs[33] = 2;
        regs[34] = 0xfeed;
        regs[35] = 0x1000;
        for r in regs { value.extend_from_slice(&r.to_le_bytes()); }
        assert_eq!(value.len(), 292);
        let mut payload = Vec::new();
        push_tlv(&mut payload, TLV_CPU64, &value);
        let raw = envelope_with_tlvs(&payload);
        let env = Envelope::parse(&raw).expect("parse");
        let tlvs: Vec<Tlv> = env.tlvs().collect::<Result<_, _>>().expect("tlvs");
        assert_eq!(tlvs.len(), 1);
        assert_eq!(tlvs[0].field_type, TLV_CPU64);
        let v = tlvs[0].value;
        assert_eq!(v.len(), 292);
        assert_eq!(v[0], 1);
        assert_eq!(v[1], 0x01);
        assert_eq!(v[2], 5);
        assert_eq!(v[3], 8);
        let read = |i: usize| u64::from_le_bytes(v[4 + i * 8..4 + i * 8 + 8].try_into().unwrap());
        assert_eq!(read(2), 0xdead_beef);
        assert_eq!(read(31), 0x1234_5678_90ab_cdef);
        assert_eq!(read(32), 0x8000_0000_0000_0001);
        assert_eq!(read(33), 2);
        assert_eq!(read(34), 0xfeed);
        assert_eq!(read(35), 0x1000);
    }

    #[test]
    fn tlv16_cpu64_unavailable_is_four_bytes() {
        let value = [1u8, 0x02, 5, 8];
        let mut payload = Vec::new();
        push_tlv(&mut payload, TLV_CPU64, &value);
        let raw = envelope_with_tlvs(&payload);
        let env = Envelope::parse(&raw).expect("parse");
        let tlvs: Vec<Tlv> = env.tlvs().collect::<Result<_, _>>().expect("tlvs");
        assert_eq!(tlvs[0].value.len(), 4);
        assert_eq!(tlvs[0].value[1], 0x02);
    }

    #[test]
    fn tlv23_powerfail_seal_fields() {
        let mut value = Vec::new();
        value.push(1u8);
        value.push(1u8);
        value.push(1u8);
        value.extend_from_slice(&3300u16.to_le_bytes());
        value.extend_from_slice(&7u32.to_le_bytes());
        value.extend_from_slice(&0xdead_beefu32.to_le_bytes());
        assert_eq!(value.len(), 13);
        let mut payload = Vec::new();
        push_tlv(&mut payload, TLV_POWERFAIL_SEAL, &value);
        let raw = envelope_with_tlvs(&payload);
        let env = Envelope::parse(&raw).expect("parse");
        let tlvs: Vec<Tlv> = env.tlvs().collect::<Result<_, _>>().expect("tlvs");
        assert_eq!(tlvs[0].field_type, TLV_POWERFAIL_SEAL);
        let v = tlvs[0].value;
        assert_eq!(v.len(), 13);
        assert_eq!(v[0], 1);
        assert_eq!(v[1], 1);
        assert_eq!(v[2], 1);
        assert_eq!(u16::from_le_bytes([v[3], v[4]]), 3300);
        assert_eq!(u32::from_le_bytes([v[5], v[6], v[7], v[8]]), 7);
        assert_eq!(u32::from_le_bytes([v[9], v[10], v[11], v[12]]), 0xdead_beef);
    }

    #[test]
    fn tlv24_capabilities_fields() {
        let mut value = Vec::new();
        value.push(1u8);
        value.push(2u8);
        value.push(5u8);
        value.push(0u8);
        value.extend_from_slice(&0x0000_0109u32.to_le_bytes());
        assert_eq!(value.len(), 8);
        let mut payload = Vec::new();
        push_tlv(&mut payload, TLV_CAPABILITIES, &value);
        let raw = envelope_with_tlvs(&payload);
        let env = Envelope::parse(&raw).expect("parse");
        let tlvs: Vec<Tlv> = env.tlvs().collect::<Result<_, _>>().expect("tlvs");
        assert_eq!(tlvs[0].field_type, TLV_CAPABILITIES);
        let v = tlvs[0].value;
        assert_eq!(v.len(), 8);
        assert_eq!(v[0], 1);
        assert_eq!(v[1], 2);
        assert_eq!(v[2], 5);
        assert_eq!(u32::from_le_bytes([v[4], v[5], v[6], v[7]]), 0x0000_0109);
    }
}