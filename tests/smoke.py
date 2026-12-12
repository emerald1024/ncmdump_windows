"""macOS/POSIX CLI smoke test: python3 tests/smoke.py [path/to/ncm2dump]."""

import base64
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def encrypt(data, key, mask):
    encrypted = subprocess.run(
        ["openssl", "enc", "-aes-128-ecb", "-K", key.hex()],
        input=data,
        capture_output=True,
        check=True,
    ).stdout
    return bytes(byte ^ mask for byte in encrypted)


def fixture(title, file_format, payload):
    key = b"sample-key"
    key_block = encrypt(b"neteasecloudmusic" + key, b"hzHRAmso5kInbaxW", 0x64)
    metadata = {"musicName": title, "format": file_format}
    meta = b"music:" + json.dumps(metadata, ensure_ascii=False).encode()
    meta_block = bytes(
        byte ^ 0x63
        for byte in b"163 key(Don't modify):"
        + base64.b64encode(encrypt(meta, b"#14ljk_!\\]&0U<'(", 0))
    )
    box = list(range(256))
    j = 0
    for i in range(256):
        j = (box[i] + j + key[i % len(key)]) % 256
        box[i], box[j] = box[j], box[i]
    audio = bytes(
        byte ^ box[(box[k] + box[(box[k] + k) % 256]) % 256]
        for i, byte in enumerate(payload, 1)
        for k in [i % 256]
    )
    return (
        b"CTENFDAM\0\0"
        + struct.pack("<I", len(key_block)) + key_block
        + struct.pack("<I", len(meta_block)) + meta_block
        + bytes(13) + audio
    )


def main():
    default_binary = Path(__file__).resolve().parents[1] / "ncm2dump"
    binary = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else default_binary
    with tempfile.TemporaryDirectory() as tmp:
        directory = Path(tmp)

        def run(*args, ok=True):
            result = subprocess.run(
                [binary, *args], cwd=directory, capture_output=True, text=True
            )
            assert result.returncode == (0 if ok else 1), result
            assert "Sanitizer" not in result.stderr, result

        payload = bytes(range(256)) * 129
        first = directory / "\u5c0f\u6837.ncm"
        data = fixture("\u5c0f\u6837", "mp3", payload)
        first.write_bytes(data)
        run("-h")
        run(first.name)
        output = first.with_suffix(".mp3")
        assert output.read_bytes() == payload and first.exists()
        run("-x", first.name, ok=False)
        assert first.exists() and output.read_bytes() == payload

        batch = directory / "batch"
        batch.mkdir()
        (batch / "a").touch()
        for name, file_format in [("first", "mp3"), ("second", "flac")]:
            (batch / f"{name}.ncm").write_bytes(fixture(name, file_format, payload))
        run("-j", "8", "-x", "-d", str(batch))
        assert not list(batch.glob("*.ncm"))
        assert (batch / "first.mp3").read_bytes() == payload
        assert (batch / "second.flac").read_bytes() == payload

        truncated = directory / "truncated.ncm"
        for size in (0, 7, 16, 48):
            truncated.write_bytes(data[:size])
            run("-x", truncated.name, ok=False)
            assert truncated.read_bytes() == data[:size]
        run("missing.ncm", ok=False)
        assert not (directory / "missing.ncm").exists()
        run("x", ok=False)
        run("-j", "0", first.name, ok=False)
    print("macOS/POSIX CLI smoke test passed")


if __name__ == "__main__":
    main()
