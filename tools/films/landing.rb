# A craft lands on the first strip's north pad at night: it passes under the camera at 200 m, which follows it
# down the skyscraper strip; then it floats up over the roofs until it looks down the cylinder to the far end.
# 40 s. From build-release/:
#   ./eschaton --noclip --pos 7130 27585 200 --view 180 -10 --script ../tools/films/landing.rb \
#              --film film/landing.mkv --film-size 1920x1080 --film-secs 40
# (--film-size 960x540 --film-fps 30 --film-blur 1 for a rough look, in a few seconds)
Light.mode = :night
START = -18.5      # s from touchdown at the first frame
EYE = [[0.0, 7130.0, 27585.0, 200.0], [2.5, 7130.0, 27497.0, 176.0], [5.0, 7129.0, 27385.0, 140.0], [8.0, 7128.0, 27240.0, 109.0],
       [11.0, 7128.0, 27170.0, 93.0], [14.0, 7129.0, 27143.0, 79.0], [17.0, 7129.0, 27131.0, 67.0], [20.5, 7128.0, 27126.0, 62.0],
       [23.5, 7127.0, 27128.0, 88.0], [27.0, 7122.0, 27134.0, 210.0], [31.0, 7115.0, 27140.0, 405.0], [35.0, 7111.0, 27140.0, 545.0],
       [38.0, 7110.0, 27136.0, 590.0], [41.0, 7110.0, 27130.0, 600.0]]
AIM = [[0.0, 7112.0, 27360.0, 88.0], [2.5, 7112.0, 27280.0, 86.0], [5.0, 7111.0, 27190.0, 80.0], [8.0, 7109.0, 27080.0, 66.0],
       [11.0, 7107.0, 27040.0, 53.0], [14.0, 7106.0, 27035.0, 41.0], [17.0, 7105.0, 27035.0, 33.0], [20.5, 7105.0, 27036.0, 31.0]]
LENS = [[0.0, 58.0], [8.0, 50.0], [20.5, 43.0], [34.0, 60.0], [41.0, 62.0]]
FAR  = [180.0, -5.0]      # yaw and pitch at the end: along the axis, a little down
Film.path do |t|
  Craft.show(0, :pad, START - 1.0) if t <= -0.9999
  Camera.x, Camera.y, Camera.alt = *Film.curve(EYE, t)
  Camera.look_at(*Film.curve(AIM, t))
  # From the pad to the far end, the shortest way round.
  e = Film.ease(t, 21.5, 36.5)
  if e > 0
    turn = (FAR[0] - Camera.yaw + 540.0) % 360.0 - 180.0
    Camera.yaw   += turn * e
    Camera.pitch += (FAR[1] - Camera.pitch) * e
  end
  Camera.fov = Film.curve(LENS, t)[0]
end
