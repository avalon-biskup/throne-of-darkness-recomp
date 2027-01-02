#pragma once
/* out[0..n-1]: n pictures evenly between a and b; all w x h, RGBA with the colour multiplied by the opacity. The result says how badly a and b fit together, 0 to 1; above limit nothing is drawn.
   fire: flames and glows may shine through each other, so they are always mixed, and nothing is too different. Pictures that are only added to what is behind them have no opacity, and get none. */
float morph(const unsigned *a, const unsigned *b, int w, int h, int n, unsigned **out, float limit, int fire);
