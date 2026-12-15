const motion = window.matchMedia('(prefers-reduced-motion: reduce)')
const video = document.querySelector('video')
const toggle = document.querySelector('#playback')
const chapters = [...document.querySelectorAll('.chapter')]
const shots = chapters.map((button) =>
  document.getElementById(button.dataset.shot),
)
let current = 0
let useStills = true
let frame

function select(index) {
  current = index
  chapters.forEach((button, i) => {
    button.setAttribute('aria-pressed', i === index)
    shots[i].hidden = !useStills || i !== index
  })
}

function showStills() {
  useStills = true
  chapters.forEach((button) => button.style.removeProperty('--progress'))
  video.pause()
  video.hidden = toggle.hidden = true
  if (video.hasAttribute('src')) {
    video.removeAttribute('src')
    video.load()
  }
  select(current)
}

function showFilm() {
  if (motion.matches) return showStills()
  useStills = false
  video.hidden = toggle.hidden = false
  select(0)
  updateProgress()
  video.src = video.canPlayType('video/webm; codecs="vp9"')
    ? 'klap.webm'
    : 'klap.mp4'
  video.play().catch((error) => {
    if (error.name !== 'AbortError') showStills()
  })
}

function playbackState() {
  toggle.setAttribute('aria-label', video.paused ? 'Play demo' : 'Pause demo')
  toggle
    .querySelector('path')
    .setAttribute(
      'd',
      video.paused ? 'M6 4v16l13-8z' : 'M5 4h5v16H5zM14 4h5v16h-5z',
    )
}

toggle.onclick = () => {
  if (video.paused) video.play().catch(showStills)
  else video.pause()
}
chapters.forEach((button, index) => {
  button.onclick = () => {
    select(index)
    if (!useStills) video.currentTime = Number(button.dataset.time)
  }
})
// The Select shortcut skips the intro, but the first chapter includes it.
const starts = chapters.map((button, i) =>
  i === 0 ? 0 : Number(button.dataset.time),
)

function updateProgress() {
  if (useStills) return
  const time = video.currentTime
  const index = starts.findLastIndex((start) => start <= time)
  if (index !== current) select(index)
  const end = starts[index + 1] ?? video.duration
  const fraction = (time - starts[index]) / (end - starts[index])
  chapters[index].style.setProperty('--progress', `${fraction * 100}%`)
}

function followPlayback() {
  updateProgress()
  frame = requestAnimationFrame(followPlayback)
}

function stopTracking() {
  cancelAnimationFrame(frame)
  updateProgress()
}

video.addEventListener('playing', () => {
  cancelAnimationFrame(frame)
  if (!video.paused && !useStills) followPlayback()
})
video.addEventListener('waiting', stopTracking)
video.addEventListener('seeked', updateProgress)
video.addEventListener('pause', stopTracking)
video.addEventListener('error', showStills)
video.addEventListener('play', playbackState)
video.addEventListener('pause', playbackState)
motion.addEventListener('change', showFilm)
document.querySelector('.switch').hidden = false
showFilm()

const gettingStarted = document.querySelector('#get-started')
const download = document.querySelector('.action')
const arrow = download.querySelector('svg')
let highlightTimer
let flight

function highlight() {
  gettingStarted.classList.add('highlighted')
  highlightTimer = setTimeout(
    () => gettingStarted.classList.remove('highlighted'),
    1400,
  )
}

function flyArrow() {
  const from = arrow.getBoundingClientRect()
  const to = gettingStarted.getBoundingClientRect()
  const x = from.left + from.width / 2
  const y = from.top + from.height / 2
  // Keep the flight in viewport coordinates while the anchor scrolls.
  const margin = parseFloat(getComputedStyle(gettingStarted).scrollMarginTop)
  const maxScroll = Math.max(
    0,
    document.documentElement.scrollHeight - innerHeight,
  )
  const landingScroll = Math.min(maxScroll, to.top + scrollY - margin)
  const end = to.top + scrollY - landingScroll + 15
  const gutter = Math.max(22, to.left - 30)
  const icon = arrow.cloneNode(true)
  icon.classList.add('flying-arrow')
  const path =
    end > y + 120
      ? `C ${x} ${y + 76} ${gutter} ${y + 45} ${gutter} ${(y + end) / 2}
       S ${x + 18} ${end - 85} ${x} ${end}`
      : `C ${x} ${y + 84} ${gutter} ${y + 64} ${gutter} ${y}
       C ${gutter} ${end - 72} ${x} ${end - 72} ${x} ${end}`
  icon.style.offsetPath = `path("M ${x} ${y} ${path.replace(/\s+/g, ' ')}")`
  document.body.append(icon)
  arrow.style.visibility = 'hidden'

  flight = icon.animate(
    [
      { offsetDistance: '0%', transform: 'scale(1)' },
      {
        offsetDistance: '0%',
        transform: 'translateY(-5px) scale(1.08)',
        offset: 0.1,
        easing: 'ease-in',
      },
      { offsetDistance: '24%', transform: 'rotate(22deg)', offset: 0.32 },
      {
        offsetDistance: '70%',
        transform: 'rotate(-18deg)',
        offset: 0.54,
        easing: 'ease-out',
      },
      { offsetDistance: '100%', transform: 'scale(1.15, .85)', offset: 0.72 },
      { offsetDistance: '100%', transform: 'translateY(-9px)', offset: 0.8 },
      {
        offsetDistance: '100%',
        transform: 'scale(1)',
        offset: 0.89,
        opacity: 1,
      },
      { offsetDistance: '100%', transform: 'scale(.5)', opacity: 0 },
    ],
    { duration: 980, fill: 'forwards' },
  )
  function cleanup() {
    icon.remove()
    arrow.style.visibility = ''
    flight = null
  }
  flight.onfinish = cleanup
  flight.oncancel = cleanup
}

download.addEventListener('click', (event) => {
  if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return
  clearTimeout(highlightTimer)
  if (motion.matches || !CSS.supports('offset-path', 'path("M0 0 L1 1")')) {
    highlight()
    return
  }
  if (!flight) flyArrow()
  highlightTimer = setTimeout(highlight, 590)
})
