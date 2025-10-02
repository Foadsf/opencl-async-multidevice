# plot.gp — log/log plot of timings.csv produced by main.c

set datafile separator comma
set grid

# Fill the window area: keep legend inside and tighten margins a bit
unset key
set key at graph 0.02,0.98  # top-left inside the plot
set key left top opaque     # readable box, uses plot area (not outside)
set key autotitle columnhead

set xlabel "Array length (elements, log2)"
set ylabel "Elapsed time (ms, log10)"
set title "Async multi-device vector add (total vs per-device)"

# Slightly tighter margins so the plot fills the window better
set lmargin at screen 0.12
set rmargin at screen 0.98
set tmargin at screen 0.95
set bmargin at screen 0.15

# Log scales
set logscale x 2
set logscale y 10

# Plot: ignore zeros on log scale
plot \
  "timings.csv" using 1:( ($2>0)?$2:1/0 ) with linespoints title "Total (max queue span)", \
  "" using 1:( ($3>0)?$3:1/0 ) with linespoints, \
  "" using 1:( ($4>0)?$4:1/0 ) with linespoints, \
  "" using 1:( ($5>0)?$5:1/0 ) with linespoints

pause -1