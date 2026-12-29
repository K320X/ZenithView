// Optional developer tool. The checked-in icon is sufficient for Windows builds.
const fs = require('node:fs/promises')
const path = require('node:path')
const sharp = require('sharp')

async function build() {
  const sizes = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
  const svg = await fs.readFile(path.join(__dirname, 'zenith.svg'))
  const header = Buffer.alloc(6 + 16 * sizes.length)
  header.writeUInt16LE(1, 2)
  header.writeUInt16LE(sizes.length, 4)
  const images = []
  let offset = header.length
  for (const [index, size] of sizes.entries()) {
    const png = await sharp(svg, { density: 288 }).resize(size, size).png().toBuffer()
    const entry = 6 + 16 * index
    header[entry] = header[entry + 1] = size % 256
    header.writeUInt16LE(1, entry + 4)
    header.writeUInt16LE(32, entry + 6)
    header.writeUInt32LE(png.length, entry + 8)
    header.writeUInt32LE(offset, entry + 12)
    images.push(png)
    offset += png.length
  }
  await fs.writeFile(path.join(__dirname, 'zenith.ico'), Buffer.concat([header, ...images]))
}
build().catch(error => { console.error(error); process.exitCode = 1 })
