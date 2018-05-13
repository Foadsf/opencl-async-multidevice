set terminal qt

set logscale y
set logscale x 2 

set datafile separator ","

plot 'data.csv' using 1:2 title 'CPU'  with lines,\
'data.csv' using 1:3 title 'GPU1'  with lines,\
'data.csv' using 1:4 title 'GPU2'  with lines,\

pause -1