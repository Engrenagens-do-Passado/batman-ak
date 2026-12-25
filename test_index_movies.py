"""@brief Exercise the movie reference builder on synthetic packets, without footage or external processes."""

import hashlib
import io
import struct
import unittest

from index_movies import packets


def packet(tag, data, padding=0):
    """@brief Construct the 32-byte CRI header and explicit trailing padding."""
    header = bytearray(32)
    header[:4] = tag
    struct.pack_into(">IHH", header, 4, 24 + len(data) + padding, 24, padding)
    return bytes(header) + data + bytes(padding)


class MovieIndexTests(unittest.TestCase):
    """@brief Invalid extents or video formats must stop publication before any movie can be selected."""

    def test_packet_isolation(self):
        """@brief Subtitle hashes exclude padding while the video decoder never receives sound."""
        image = bytes.fromhex("000001b378043814")
        data = packet(b"@SFA", b"skip") + packet(b"@SBT", b"test", 11) + packet(b"@SFV", image, 7)
        output = io.BytesIO()
        digest = hashlib.sha256()
        self.assertEqual(packets(io.BytesIO(data), digest, output), 1)
        self.assertEqual(digest.digest(), hashlib.sha256(b"test").digest())
        self.assertEqual(output.getvalue(), image)

    def test_bad_packets(self):
        """@brief Reject a short header, missing bytes, impossible padding and unsupported frame rate."""
        damaged = bytearray(packet(b"@SFV", b"x"))
        damaged[11] = 2
        for data in [b"@SFV", packet(b"@SBT", b"abc")[:-1], damaged,
                     packet(b"@SFV", bytes.fromhex("000001b378043813"))]:
            with self.subTest(data=data), self.assertRaises(ValueError):
                packets(io.BytesIO(data), hashlib.sha256(), io.BytesIO())


if __name__ == "__main__":
    unittest.main()
