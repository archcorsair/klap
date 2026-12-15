const motion = window.matchMedia('(prefers-reduced-motion: reduce)')
const video = document.querySelector('video')
const toggle = document.querySelector('#playback')
const chapters = [...document.querySelectorAll('.chapter')]
const shots = chapters.map((button) =>
  document.getElementById(button.dataset.shot),
)
let current = 0
let useStills = true

function select(index) {
  current = index
  chapters.forEach((button, i) => {
    button.setAttribute('aria-pressed', i === index)
    shots[i].hidden = !useStills || i !== index
  })
}

function showStills() {
  useStills = true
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
video.addEventListener('timeupdate', () => {
  if (useStills) return
  const index = video.currentTime >= 8.5 ? 2 : video.currentTime >= 4 ? 1 : 0
  if (index !== current) select(index)
})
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
