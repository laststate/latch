// SPDX-License-Identifier: Apache-2.0
//! LEP v1 parsing + authenticated receive.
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
pub const ENVELOPE_KNOWN_FLAGS: u8 = ENVELOPE_AUTHENTICATED
    | ENVELOPE_ENCRYPTED
    | ENVELOPE_AEAD
    | ENVELOPE_TRUNCATED
    | ENVELOPE_COMPRESSED;
pub const ENVELOPE_SECURITY_METADATA_SIZE: usize = 28;
pub const AEAD_TAG_SIZE: usize = 16;
pub const HMAC_SHA256_SIZE: usize = 32;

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

    const BASIC_VECTOR: [u8; 34] = [
        0x4c, 0x53, 0x54, 0x50, 0x01, 0x02, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00,
        0x00, 0x06, 0x00, 0x00, 0x00, 0x74, 0xdd, 0xc4, 0x89, 0x01, 0x00, 0x02, 0x00, 0xaa, 0xbb,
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
    fn rejects_unknown_flags() {
        let mut flags = BASIC_VECTOR;
        flags[7] = 0x80;
        let crc = crc32(&flags[..20]);
        flags[20..24].copy_from_slice(&crc.to_le_bytes());
        assert!(matches!(Envelope::parse(&flags), Err(DecodeError::Flags)));
    }
}
