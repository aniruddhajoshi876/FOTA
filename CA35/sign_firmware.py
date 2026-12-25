"""Sign firmware.bin beside this script using the local FOTA P-256 key."""

import sys
from pathlib import Path

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, utils


def main() -> None:
    folder = Path(__file__).resolve().parent
    key_path = Path.home() / ".mfe-fota" / "p256" / "private.pem"
    firmware = (folder / "firmware.bin").read_bytes()
    if not firmware:
        raise ValueError("firmware.bin is empty")

    # The signing key stays on the PC.
    key = serialization.load_pem_private_key(key_path.read_bytes(), password=None)
    if not isinstance(key, ec.EllipticCurvePrivateKey) or not isinstance(
        key.curve, ec.SECP256R1
    ):
        raise ValueError("Expected an ECDSA P-256 private key")

    # ECDSA hashes the original firmware bytes with SHA-256 exactly once.
    der_signature = key.sign(firmware, ec.ECDSA(hashes.SHA256()))

    # micro-ecc expects two fixed-width big-endian integers instead of DER.
    r, s = utils.decode_dss_signature(der_signature)
    signature = r.to_bytes(32, "big") + s.to_bytes(32, "big")

    output = folder / "signature.bin"
    output.write_bytes(signature)
    print(f"Signed {len(firmware)} firmware bytes. Wrote {len(signature)} bytes to {output}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, TypeError) as error:
        sys.exit(f"Signing failed: {error}")
