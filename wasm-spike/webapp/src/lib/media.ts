import { writable } from 'svelte/store'

// Ported from the deleted js_usermedia_init in usermedia-wasm.c -- same
// directories, same behavior, just driven by Svelte instead of raw DOM.
// /music is IDBFS-backed (mounted at boot by usermedia-wasm.c's
// js_music_mount_and_load) so imports persist across reloads; /sample-tracks
// is plain MEMFS, re-fetched from the server every time, since the dev
// sample set is cheap to re-fetch and not worth spending IndexedDB quota on.
const USER_MEDIA_DIR = '/music'
const SAMPLE_TRACKS_DIR = '/sample-tracks'
const SAMPLES_DIR = '/rb/samples/'
const SAMPLE_FILES = [
  'ff-16b-2c-44100hz.mp3',
  'ff-16b-2c-44100hz.wav',
  'ff-16b-2c-44100hz.flac',
  'ff-16b-2c-44100hz.ogg',
  'ff-16b-2c-44100hz.aac',
  'ff-16b-2c-44100hz.opus',
  'ff-16b-2c-44100hz.ac3',
  'ff-16b-2c-44100hz.wma',
  'ff-16b-2c-44100hz.m4a',
  'ff-16b-2c-44100hz.mp4',
  'ff-16b-2c-44100hz.aiff',
]

export const mediaStatus = writable(
  `drag music onto this page (saved to ${USER_MEDIA_DIR}, persists across reloads)`,
)

interface FileEntry {
  file: File
  path: string
}

function mkdirp(path: string) {
  const FS = window.FS
  const parts = path.split('/').filter((p) => p.length)
  let cur = ''
  for (const part of parts) {
    cur += '/' + part
    try {
      FS.mkdir(cur)
    } catch {
      /* already exists */
    }
  }
}

function writeFile(base: string, relpath: string, buf: ArrayBuffer): string {
  // Keep any directory structure the user dragged in, so albums stay albums
  // rather than collapsing into one flat folder.
  let clean = relpath
  while (clean.charAt(0) === '/') clean = clean.substring(1)
  while (clean.indexOf('..') !== -1) clean = clean.split('..').join('')
  const full = base + '/' + clean
  const dir = full.substring(0, full.lastIndexOf('/'))
  mkdirp(dir)
  window.FS.writeFile(full, new Uint8Array(buf))
  return full
}

// Push /music's changes out to IndexedDB after a batch finishes. Fire and
// forget: Rockbox does not need to wait on it, and losing the last few
// seconds of writes if the tab is closed mid-sync is an acceptable risk for
// what is still a bring-up feature.
function persistMusic() {
  const FS = window.FS
  if (!FS || !window.Module.__musicPersistRoot) return
  FS.syncfs(false, (err: unknown) => {
    if (err) console.log('saving music failed: ' + err)
  })
}

function importFiles(entries: FileEntry[]) {
  const total = entries.length
  if (!total) return
  let done = 0
  let bytes = 0
  mediaStatus.set(`importing 0/${total}...`)

  const next = (i: number) => {
    if (i >= total) {
      mediaStatus.set(
        `imported ${done} file(s), ${(bytes / 1048576).toFixed(1)} MB into ${USER_MEDIA_DIR} - browse there in Rockbox (kept across reloads)`,
      )
      persistMusic()
      return
    }
    const ent = entries[i]
    const reader = new FileReader()
    reader.onload = () => {
      try {
        writeFile(USER_MEDIA_DIR, ent.path, reader.result as ArrayBuffer)
        done++
        bytes += (reader.result as ArrayBuffer).byteLength
      } catch (e) {
        console.log('import failed for ' + ent.path + ': ' + e)
      }
      if (i % 5 === 0 || i === total - 1) mediaStatus.set(`importing ${i + 1}/${total}...`)
      next(i + 1)
    }
    reader.onerror = () => {
      console.log('read failed for ' + ent.path)
      next(i + 1)
    }
    reader.readAsArrayBuffer(ent.file)
  }
  next(0)
}

function walkEntry(
  entry: any,
  prefix: string,
  out: FileEntry[],
  done: () => void,
) {
  if (entry.isFile) {
    entry.file((f: File) => {
      out.push({ file: f, path: prefix + f.name })
      done()
    }, done)
  } else if (entry.isDirectory) {
    const reader = entry.createReader()
    const readBatch = () => {
      reader.readEntries((ents: any[]) => {
        if (!ents.length) {
          done()
          return
        }
        let pending = ents.length
        ents.forEach((e) => {
          walkEntry(e, prefix + entry.name + '/', out, () => {
            if (--pending === 0) readBatch()
          })
        })
      }, done)
    }
    readBatch()
  } else {
    done()
  }
}

export function handleDrop(e: DragEvent) {
  e.preventDefault()
  const items = e.dataTransfer?.items
  const out: FileEntry[] = []

  if (items && items.length && (items[0] as any).webkitGetAsEntry) {
    let pending = items.length
    for (let i = 0; i < items.length; i++) {
      const entry = (items[i] as any).webkitGetAsEntry()
      if (!entry) {
        if (--pending === 0) importFiles(out)
        continue
      }
      walkEntry(entry, '', out, () => {
        if (--pending === 0) importFiles(out)
      })
    }
  } else {
    const fl = e.dataTransfer?.files
    if (fl) for (let j = 0; j < fl.length; j++) out.push({ file: fl[j], path: fl[j].name })
    importFiles(out)
  }
}

export function handleDragOver(e: DragEvent) {
  e.preventDefault()
  mediaStatus.set('drop to import')
}

// Opens a native file/folder picker and imports whatever comes back.
export function pickFiles(dirMode: boolean) {
  const input = document.createElement('input')
  input.type = 'file'
  input.multiple = true
  if (dirMode) {
    ;(input as any).webkitdirectory = true
    ;(input as any).directory = true
  }
  input.style.display = 'none'
  input.addEventListener('change', () => {
    const out: FileEntry[] = []
    for (let i = 0; i < input.files!.length; i++) {
      const f = input.files![i]
      out.push({ file: f, path: (f as any).webkitRelativePath || f.name })
    }
    importFiles(out)
  })
  document.body.appendChild(input)
  input.click()
  input.remove()
}

export function loadSampleTracks() {
  mkdirp(SAMPLE_TRACKS_DIR)
  const total = SAMPLE_FILES.length
  let done = 0
  let bytes = 0
  mediaStatus.set(`fetching samples 0/${total}...`)

  const next = (i: number) => {
    if (i >= total) {
      mediaStatus.set(
        `loaded ${done} sample(s), ${(bytes / 1048576).toFixed(1)} MB into ${SAMPLE_TRACKS_DIR} - browse there in Rockbox (not kept across reloads, re-fetched from the server each time)`,
      )
      return
    }
    fetch(SAMPLES_DIR + SAMPLE_FILES[i])
      .then((r) => {
        if (!r.ok) throw new Error('HTTP ' + r.status)
        return r.arrayBuffer()
      })
      .then((buf) => {
        writeFile(SAMPLE_TRACKS_DIR, SAMPLE_FILES[i], buf)
        done++
        bytes += buf.byteLength
        mediaStatus.set(`fetching samples ${i + 1}/${total}...`)
        next(i + 1)
      })
      .catch((e) => {
        console.log('sample fetch failed for ' + SAMPLE_FILES[i] + ': ' + e)
        next(i + 1)
      })
  }
  next(0)
}
