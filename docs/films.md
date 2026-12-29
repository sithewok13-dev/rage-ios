# The game's two films

RAGE opens with a film and closes with one: `base/video/rage_intro.bik` and `rage_outro.bik`. Nothing on an iPhone or iPad
plays that kind of file, and the app has no decoder for it. If you convert your own two files, the app, Serenity Now, shows the first before
a new game (with "Play the opening" on) and the second before the names of the makers. Without them nothing else is missing.

You need [ffmpeg](https://ffmpeg.org), version 4 or newer, on a computer. In the folder `base/video` of your copy, on a Mac or Linux:

```sh
for f in rage_intro rage_outro; do
  ffmpeg -i "$f.bik" -filter_complex "[0:v:0]scale=in_color_matrix=bt601:out_color_matrix=bt709,setparams=colorspace=bt709:color_primaries=bt709:color_trc=bt709,fps=30[v];[0:a:0][0:a:1][0:a:2][0:a:3]amerge=inputs=4,pan=stereo|c0=0.6*c0+0.3*c2+0.2*c4+0.42*c5|c1=0.6*c1+0.3*c3+0.2*c4+0.42*c5,alimiter=limit=0.9:level=false[a]" -map "[v]" -map "[a]" -c:v libx264 -preset medium -crf 19 -profile:v high -pix_fmt yuv420p -c:a aac -b:a 192k -movflags +faststart "$f.mp4"
done
```

On Windows, run the line that begins with `ffmpeg` twice, with the names written out in place of `$f`. Then put
`rage_intro.mp4` and `rage_outro.mp4` into `base/video` of the game's folder on the device: in the
Files app, On My iPhone > Serenity Now > the game's folder (`Rage`, if the app made it) > base > video. They take about 56 and 27 MB.

What the sound tracks are: the first is the front pair, the second the rear pair, the third the bass, and from the fourth on the
middle, where the voices are. The first film has eight of the last kind, by all appearances one for each language. The
fourth track is taken to be English because it comes first; nobody has listened to it yet. If you hear another language in
the opening, use the next one: write `[0:a:4]` in place of `[0:a:3]` for `rage_intro`, and so on up to `[0:a:10]`. The closing
film has only `[0:a:3]`.
