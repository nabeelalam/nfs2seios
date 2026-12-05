"""Validate the optional fingerprint without interpreting it as shell or asset data."""
import os
import re
import sys


def validate(value, required=False):
    if required and not value:
        raise ValueError("Classic UI requires the reviewed artwork fingerprint")
    if value and re.fullmatch(r"[0-9a-fA-F]{64}", value) is None:
        raise ValueError("Artwork fingerprint must be empty or exactly 64 hexadecimal characters")


def validate_classic(value):
    from inject_personal_artwork import OUTPUT_PACK_SHA256

    validate(value, required=True)
    if value != OUTPUT_PACK_SHA256:
        raise ValueError("Classic UI requires the exact artwork pack fingerprint from the local assembly verifier")


if __name__ == "__main__":
    try:
        value = os.environ.get("NFS_HD_ARTWORK_SHA256", "")
        if os.environ.get("NFS_CLASSIC_UI_REQUESTED") == "true":
            validate_classic(value)
        else:
            validate(value)
    except ValueError as error:
        sys.exit(str(error))
