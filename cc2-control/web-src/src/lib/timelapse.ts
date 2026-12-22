// Read only the box headers from the completed browser Blob. A transport
// error, a JSON response with HTTP 200, or a truncated last box must never
// produce a download. This checks the container, not the video codec.
export const isTimelapse = async (video: Blob) => {
  let pos = 0
  let media = false
  let movie = false
  let format = false
  // Bound work even on malformed data. Camera exports contain a handful of boxes.
  for (let n = 0; pos < video.size && n < 4096; n++) {
    const header = new DataView(await video.slice(pos, pos + 16).arrayBuffer())
    if (header.byteLength < 8) return false
    const type = header.getUint32(4)
    let size = header.getUint32(0)
    let prefix = 8
    if (size === 1) {
      if (header.byteLength < 16) return false
      size = Number(header.getBigUint64(8))
      prefix = 16
    } else if (size === 0) size = video.size - pos
    if (!Number.isSafeInteger(size) || size < prefix || size > video.size - pos) return false
    if (type === 0x66747970 && size >= prefix + 8) format = true // ftyp
    if (type === 0x6d6f6f76 && size > prefix + 8) movie = true // moov
    if (type === 0x6d646174 && size > prefix) media = true // mdat
    pos += size
  }
  return pos === video.size && format && movie && media
}

export const downloadVideo = async (url: string, name: string) => {
  const reply = await fetch(url, { cache: 'no-store', mode: 'same-origin', redirect: 'error' })
  if (reply.status !== 200 || reply.headers.get('content-type')?.split(';')[0].trim().toLowerCase() !== 'video/mp4') {
    await reply.body?.cancel()
    return false
  }
  const video = await reply.blob()
  const length = reply.headers.get('content-length')
  if (length !== null && Number(length) !== video.size) return false
  if (!(await isTimelapse(video))) return false

  const link = document.createElement('a')
  const src = URL.createObjectURL(video)
  try {
    link.href = src
    link.download = `${name.replace(/\.gcode$/i, '') || 'timelapse'}.mp4`
    document.body.append(link)
    link.click()
    return true
  } finally {
    link.remove()
    window.setTimeout(() => URL.revokeObjectURL(src), 60000)
  }
}
