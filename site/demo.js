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
let highlightTimer
document
  .querySelector('a[href="#get-started"]')
  .addEventListener('click', (event) => {
    if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return
    clearTimeout(highlightTimer)
    gettingStarted.classList.add('highlighted')
    highlightTimer = setTimeout(
      () => gettingStarted.classList.remove('highlighted'),
      1400,
    )
  })
