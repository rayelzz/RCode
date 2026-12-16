// 用原版 GlassCard 的工作台预览取样。命令参数是独立的玻璃图块预览 HTML。
// 仅重新取样时需要 Playwright、FFmpeg、zstd。应用只读取压缩纹理。
const { chromium } = require(process.env.RCODE_TEST_PLAYWRIGHT || 'playwright')
const { execFileSync } = require('node:child_process')
const fs = require('node:fs')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const frames = 136, size = 40, pad = 20, px = size * 2, cols = 8
const atlas = Buffer.alloc(2 * frames * px * px)

async function capture(browser, demo) {
  const width = size + pad * 2
  const page = await browser.newPage({ viewport: { width, height: 2 * width }, deviceScaleFactor: 2 })
  await page.goto(pathToFileURL(demo).href)
  // 两种外观同时采样。去掉字母、选中标记和投影，保留卡片本身与动态底纹。
  await page.addStyleTag({ content: `
    html,body{margin:0}
    .controls,.caption,.composer,.project:not(:first-of-type),.type,.selection{display:none!important}
    .stage,.area,.well,.rail,.project{display:grid!important;place-items:center;position:relative!important;padding:0!important;margin:0!important;inset:auto!important;width:${width}px!important;height:${width}px!important;grid-template-columns:1fr!important;background:transparent!important;border:none!important;border-radius:0!important;box-shadow:none!important}
    .demo{display:block;container-type:normal}
    .stage.day{background:rgb(230 230 230)!important}
    .stage.night{background:rgb(36 36 36)!important}
    .project:not(:first-of-type){display:none!important}
    .face{--size:${size}px!important;--dx:0px!important;--lift:0px!important;box-shadow:none!important}
  ` })
  await page.waitForSelector('.night .project:first-of-type [data-glass-ready]')
  await page.waitForSelector('.day .project:first-of-type [data-glass-ready]')
  await page.mouse.move(1,1)
  await page.waitForTimeout(500)
  const shots = []
  for (let i = 0; i < frames; i++) {
    await page.evaluate(time => {
      for (const flow of document.getAnimations()) if (flow.animationName === 'glass-marquee') {
        flow.pause()
        flow.currentTime = time
      }
      return new Promise(done => requestAnimationFrame(() => requestAnimationFrame(() => requestAnimationFrame(done))))
    }, i * 17000 / frames)
    shots.push(await page.screenshot({ clip: { x: pad, y: pad, width: size, height: size + width } }))
  }
  await page.close()
  const bytes = execFileSync('ffmpeg', ['-v','error','-f','image2pipe','-i','-','-pix_fmt','gray','-f','rawvideo','-'],
    { input: Buffer.concat(shots), maxBuffer: 8 * 1024 * 1024 })
  const stride = (size + width) * 2 * px
  if (bytes.length !== frames * stride) throw Error('玻璃图标帧数不正确')
  // 只记录高于底色的光，浅色不再叠加灰色内阴影。
  for (let theme = 0; theme < 2; theme++) {
    const base = theme ? 230 : 36
    for (let k = 0; k < frames; k++) {
      const frame = k + theme * frames
      const from = k * stride + (theme ? 0 : stride - px * px)
      for (let i = 0; i < px * px; i++) {
        const x = (frame % cols) * px + i % px
        const y = Math.floor(frame / cols) * px + Math.floor(i / px)
        atlas[y * cols * px + x] = Math.round(255 * Math.max(0, bytes[from+i] - base) / (255 - base))
      }
    }
  }
}

async function main() {
  if (!process.argv[2]) throw Error('请提供玻璃图块的预览 HTML 路径')
  const browser = await chromium.launch({ headless:true, executablePath: process.env.CHROME, args:['--enable-unsafe-swiftshader'] })
  try {
    await capture(browser, path.resolve(process.argv[2]))
    const data = execFileSync('zstd', ['-q', '-19', '-c'], { input: atlas })
    fs.writeFileSync(path.resolve(__dirname, '../packaging/icons/project-glass.alpha.zst'), data)
  } finally {
    await browser.close()
  }
}
main().catch(error => { console.error(error); process.exitCode = 1 })

