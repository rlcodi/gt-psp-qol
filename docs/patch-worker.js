/* global QOL_RELEASES, BinFile, HashCalculator, VCDIFF */
'use strict';

importScripts('releases.js?v=auto-grid', 'vendor/rompatcher/BinFile.js',
  'vendor/rompatcher/HashCalculator.js', 'vendor/rompatcher/RomPatcher.format.vcdiff.js');

const chunkSize = 4 * 1024 * 1024;
const crcTable = Uint32Array.from({ length: 256 }, (_, index) => {
  let value = index;
  for (let bit = 0; bit < 8; bit++) {
    value = (value >>> 1) ^ ((value & 1) ? 0xedb88320 : 0);
  }
  return value;
});

// The VCDIFF decoder calls this global when verifying an xdelta window.
function adler32(file, offset, length) {
  return HashCalculator.adler32(file._u8array.buffer, offset, length);
}

function update(message, percent) {
  self.postMessage({ type: 'progress', message, percent });
}

async function checksum(size, readChunk, message) {
  let crc = 0xffffffff;
  let lastPercent = -1;
  for (let offset = 0; offset < size; offset += chunkSize) {
    const bytes = await readChunk(offset, offset + chunkSize);
    for (const byte of bytes) crc = (crc >>> 8) ^ crcTable[(crc ^ byte) & 255];
    const percent = Math.round(100 * (offset + bytes.length) / size);
    if (percent !== lastPercent) update(message, percent);
    lastPercent = percent;
  }
  return ((crc ^ 0xffffffff) >>> 0).toString(16).padStart(8, '0').toUpperCase();
}

async function loadPatch(release) {
  update('Downloading the selected patch…');
  const response = await fetch(release.patchPath, { signal: AbortSignal.timeout(120000) });
  if (!response.ok) throw new Error('The selected patch could not be downloaded.');
  const bytes = await response.arrayBuffer();
  if (bytes.byteLength !== release.patchBytes) throw new Error('The patch download has the wrong size.');
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  const hash = Array.from(digest, byte => byte.toString(16).padStart(2, '0')).join('');
  if (hash !== release.patchSha256) throw new Error('The patch download failed verification.');
  return bytes;
}

self.onmessage = async ({ data: { file, key } }) => {
  try {
    const candidates = QOL_RELEASES.filter(release =>
      release.features === key && release.inputBytes === file?.size);
    if (!candidates.length) throw new Error('This selection has no patch for an ISO of this size.');

    const crc = await checksum(file.size, async (start, end) =>
      new Uint8Array(await file.slice(start, end).arrayBuffer()), 'Checking your original ISO…');
    const release = candidates.find(candidate => candidate.inputCrc32 === crc);
    if (!release) throw new Error(`Unsupported ISO (CRC32 ${crc}). Choose a supported original ISO.`);

    const patch = VCDIFF.fromFile(new BinFile(await loadPatch(release)));
    if (!patch) throw new Error('The selected release is not a valid xdelta patch.');
    update('Reading your original ISO…');
    const original = new BinFile(await file.arrayBuffer());
    update('Applying patch…');
    const result = patch.apply(original, true);
    const bytes = result._u8array;
    if (bytes.byteLength !== release.outputBytes ||
        await checksum(bytes.byteLength, (start, end) => bytes.subarray(start, end),
          'Verifying the patched ISO…') !== release.outputCrc32) {
      throw new Error('The patched ISO failed verification.');
    }
    self.postMessage({ type: 'ready', name: release.outputName, buffer: bytes.buffer }, [bytes.buffer]);
  } catch (error) {
    const message = error instanceof RangeError ? 'The browser could not allocate memory for this ISO.'
      : error.name === 'TimeoutError' ? 'The patch download timed out.'
        : error.message || 'Patching failed.';
    self.postMessage({ type: 'error', message });
  }
};
