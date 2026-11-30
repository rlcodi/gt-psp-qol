'use strict';

const form = document.querySelector('#patch-form');
const features = document.querySelector('#features');
const rotatingDealers = document.querySelector('#rotating-dealers');
const dealerCount = document.querySelector('#dealer-count');
const iso = document.querySelector('#iso');
const filename = document.querySelector('#iso-filename');
const apply = document.querySelector('#apply');
const cancel = document.querySelector('#cancel');
const status = document.querySelector('#status');
const progress = document.querySelector('#progress');
const download = document.querySelector('#download');
let worker;
let downloadUrl;

function selectedKey() {
  const selected = Array.from(features.querySelectorAll('input[name=feature]:checked'), input => input.value);
  if (rotatingDealers.checked) selected.push(`dealers-${dealerCount.value}`);
  return selected.sort().join('+');
}

function clearDownload() {
  if (downloadUrl) URL.revokeObjectURL(downloadUrl);
  downloadUrl = undefined;
  download.hidden = true;
  download.removeAttribute('href');
}

function refresh() {
  filename.title = iso.files[0]?.name ?? '';
  filename.textContent = filename.title || 'No file chosen';
  const key = selectedKey();
  const releases = QOL_RELEASES.filter(release => release.features === key);
  features.disabled = Boolean(worker);
  dealerCount.disabled = !rotatingDealers.checked;
  iso.disabled = Boolean(worker);
  apply.disabled = Boolean(downloadUrl) || iso.disabled || !releases.length || !iso.files.length;
  cancel.hidden = !worker;
  progress.hidden = !worker;
  if (!worker) {
    status.textContent = !key ? 'Choose at least one option.'
      : !releases.length ? 'A patch is unavailable for this selection.'
        : iso.files.length ? 'Ready to check your ISO.' : 'Choose an unmodified ISO.';
  }
}

function stop(message) {
  worker?.terminate();
  worker = undefined;
  refresh();
  status.textContent = message;
}

form.addEventListener('change', () => {
  clearDownload();
  refresh();
});
cancel.addEventListener('click', () => stop('Patching canceled.'));
form.addEventListener('submit', event => {
  event.preventDefault();
  if (apply.disabled) return;
  const key = selectedKey();
  clearDownload();
  try {
    worker = new Worker('patch-worker.js?v=auto-grid');
  } catch {
    status.textContent = 'The patcher could not start. Open it from a web server.';
    return;
  }
  worker.onmessage = ({ data }) => {
    if (data.type === 'progress') {
      status.textContent = data.message;
      if (data.percent === undefined) progress.removeAttribute('value');
      else progress.value = data.percent;
    } else if (data.type === 'ready') {
      downloadUrl = URL.createObjectURL(new Blob([data.buffer], { type: 'application/octet-stream' }));
      download.href = downloadUrl;
      download.download = data.name;
      download.hidden = false;
      stop('Your patched ISO is ready to download.');
      download.focus();
    } else if (data.type === 'error') {
      stop(data.message);
    }
  };
  worker.onerror = () => stop('The patch worker could not finish.');
  refresh();
  status.textContent = 'Starting the patcher…';
  progress.removeAttribute('value');
  worker.postMessage({ key, file: iso.files[0] });
});
window.addEventListener('pagehide', event => {
  if (!event.persisted) clearDownload();
});
refresh();
