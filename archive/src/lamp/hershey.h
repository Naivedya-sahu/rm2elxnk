#pragma once
#include <string>

void act_on_line(std::string);

struct HersheyGlyph {
  int lbearing;
  int rbearing;
  int npts;
  const signed char *data;
};

#define HERSHEY_GLYPH(lb, rb, arr) { lb, rb, (int)(sizeof(arr)/sizeof((arr)[0])/2), arr }

static const signed char hd_space[]   = {0,0};
static const signed char hd_excl[]    = {5,12, 5,2, -50,0, 5,-1, 5,-2};
static const signed char hd_dquote[]  = {4,14, 4,8, -50,0, 10,14, 10,8};
static const signed char hd_hash[]    = {4,21, 11,17, 9,-7, -50,0, 17,17, 15,-7, -50,0, 4,7, 18,7, -50,0, 4,3, 18,3};
static const signed char hd_percent[] = {4,21, 18,-1, -50,0, 7,15, 8,14, 8,16, 7,17, 6,17, 5,16, 5,14, 6,13, 7,13, 8,14, -50,0, 15,4, 16,3, 16,5, 15,6, 14,6, 13,5, 13,3, 14,2, 15,2, 16,3};
static const signed char hd_amp[]     = {15,14, 8,13, 7,12, 7,11, 8,10, 11,9, 14,8, 15,6, 15,5, 14,4, 13,4, 12,5, 11,7, 8,13, 8,15, 9,16, 10,16, 11,15, 11,13, 8,10};
static const signed char hd_squote[]  = {5,17, 4,15, 3,14, 3,16, 4,17, 5,17, 6,16, 6,14, 5,13, 4,13};
static const signed char hd_lparen[]  = {11,16, 9,13, 8,10, 8,7, 9,4, 11,1};
static const signed char hd_rparen[]  = {7,16, 9,13, 10,10, 10,7, 9,4, 7,1};
static const signed char hd_star[]    = {11,13, 11,7, -50,0, 7,11, 15,9, -50,0, 15,11, 7,9};
static const signed char hd_plus[]    = {13,13, 13,1, -50,0, 7,7, 19,7};
static const signed char hd_comma[]   = {6,2, 5,1, 5,-1, 6,-2, 7,-1, 6,0};
static const signed char hd_minus[]   = {4,7, 18,7};
static const signed char hd_period[]  = {5,1, 5,0, 6,0, 6,1, 5,1};
static const signed char hd_slash[]   = {18,0, 4,17};
static const signed char hd_0[]       = {9,21, 6,18, 5,15, 5,6, 6,3, 9,1, 13,1, 16,3, 17,6, 17,15, 16,18, 13,21, 9,21};
static const signed char hd_1[]       = {6,15, 8,17, 11,21, 11,0};
static const signed char hd_2[]       = {5,15, 6,17, 8,21, 12,21, 14,17, 14,13, 4,0, 15,0};
static const signed char hd_3[]       = {5,15, 6,17, 8,21, 12,21, 14,17, 14,13, 11,10, -50,0, 11,10, 14,7, 14,3, 12,0, 8,0, 6,3, 5,5};
static const signed char hd_4[]       = {14,21, 4,6, 17,6, -50,0, 14,21, 14,0};
static const signed char hd_5[]       = {14,21, 4,21, 3,11, 5,13, 8,14, 12,14, 15,11, 15,5, 12,2, 8,1, 5,2, 3,5};
static const signed char hd_6[]       = {14,16, 12,18, 9,21, 6,21, 4,18, 3,13, 3,7, 4,3, 7,1, 10,1, 13,3, 14,7, 14,10, 13,13, 10,14, 7,13, 4,10, 3,7};
static const signed char hd_7[]       = {4,21, 17,21, 10,0};
static const signed char hd_8[]       = {8,21, 5,18, 4,15, 4,12, 5,10, 8,9, 13,9, 16,10, 17,12, 17,15, 16,18, 13,21, 8,21, -50,0, 8,9, 5,6, 4,3, 4,0, -50,0, 4,0, 5,-2, 8,-3, 13,-3, 16,-2, 17,0, 17,3, 16,6, 13,9};
static const signed char hd_9[]       = {16,14, 14,16, 11,18, 8,18, 6,16, 5,13, 5,10, 6,7, 9,5, 12,5, 15,7, 16,10, 16,14, 14,17, 11,21, 8,21, 5,18};
static const signed char hd_colon[]   = {5,12, 5,11, 6,11, 6,12, 5,12, -50,0, 5,2, 5,1, 6,1, 6,2, 5,2};
static const signed char hd_semicol[] = {5,12, 5,11, 6,11, 6,12, 5,12, -50,0, 6,1, 5,-1, 6,-2, 7,-1, 6,0};
static const signed char hd_lt[]      = {19,1, 4,8, 19,15};
static const signed char hd_eq[]      = {4,8, 18,8, -50,0, 4,4, 18,4};
static const signed char hd_gt[]      = {4,1, 19,8, 4,15};
static const signed char hd_quest[]   = {3,15, 5,18, 8,21, 12,21, 14,18, 14,14, 11,11, 11,7, -50,0, 11,2, 11,0, 12,0, 12,2, 11,2};
static const signed char hd_at[]      = {14,11, 13,13, 11,14, 8,14, 6,13, 5,11, 5,8, 6,6, 8,5, 11,5, 13,6, 14,8, -50,0, 14,14, 14,5, 16,3, 19,2, 21,3, 21,6, 20,9, 19,12, 17,14, 14,17, 11,18, 8,18, 5,17, 3,15, 2,12, 2,9, 3,6, 5,4, 8,2, 11,1, 14,1};
static const signed char hd_A[]       = {9,21, 1,0, -50,0, 9,21, 17,0, -50,0, 4,7, 14,7};
static const signed char hd_B[]       = {4,21, 4,0, -50,0, 4,21, 11,21, 14,20, 15,18, 15,16, 14,14, 11,13, -50,0, 4,13, 11,13, 14,12, 15,10, 15,7, 14,5, 11,4, 4,4};
static const signed char hd_C[]       = {18,16, 17,18, 15,20, 13,21, 9,21, 7,20, 5,18, 4,16, 3,13, 3,8, 4,5, 5,3, 7,1, 9,0, 13,0, 15,1, 17,3, 18,5};
static const signed char hd_D[]       = {4,21, 4,0, -50,0, 4,21, 11,21, 14,20, 16,18, 17,16, 17,5, 16,3, 14,1, 11,0, 4,0};
static const signed char hd_E[]       = {4,21, 4,0, -50,0, 4,21, 17,21, -50,0, 4,13, 12,13, -50,0, 4,0, 17,0};
static const signed char hd_F[]       = {4,21, 4,0, -50,0, 4,21, 17,21, -50,0, 4,13, 12,13};
static const signed char hd_G[]       = {18,16, 17,18, 15,20, 13,21, 9,21, 7,20, 5,18, 4,16, 3,13, 3,8, 4,5, 5,3, 7,1, 9,0, 13,0, 15,1, 17,3, 18,5, 18,8, -50,0, 13,8, 18,8};
static const signed char hd_H[]       = {4,21, 4,0, -50,0, 18,21, 18,0, -50,0, 4,11, 18,11};
static const signed char hd_I[]       = {4,21, 11,21, -50,0, 7,21, 7,0, -50,0, 4,0, 11,0};
static const signed char hd_J[]       = {10,21, 17,21, -50,0, 14,21, 14,4, 13,1, 11,0, 9,0, 7,1, 6,3, 6,5};
static const signed char hd_K[]       = {4,21, 4,0, -50,0, 18,21, 4,7, -50,0, 8,11, 18,0};
static const signed char hd_L[]       = {4,21, 4,0, -50,0, 4,0, 16,0};
static const signed char hd_M[]       = {4,21, 4,0, -50,0, 4,21, 12,0, -50,0, 20,21, 12,0, -50,0, 20,21, 20,0};
static const signed char hd_N[]       = {4,21, 4,0, -50,0, 4,21, 18,0, -50,0, 18,21, 18,0};
static const signed char hd_O[]       = {9,21, 7,20, 5,18, 4,16, 3,13, 3,8, 4,5, 5,3, 7,1, 9,0, 13,0, 15,1, 17,3, 18,5, 19,8, 19,13, 18,16, 17,18, 15,20, 13,21, 9,21};
static const signed char hd_P[]       = {4,21, 4,0, -50,0, 4,21, 13,21, 16,20, 17,18, 17,15, 16,13, 13,12, 4,12};
static const signed char hd_Q[]       = {9,21, 7,20, 5,18, 4,16, 3,13, 3,8, 4,5, 5,3, 7,1, 9,0, 13,0, 15,1, 17,3, 18,5, 19,8, 19,13, 18,16, 17,18, 15,20, 13,21, 9,21, -50,0, 12,4, 18,-2};
static const signed char hd_R[]       = {4,21, 4,0, -50,0, 4,21, 13,21, 16,20, 17,18, 17,15, 16,13, 13,12, 4,12, -50,0, 11,12, 17,0};
static const signed char hd_S[]       = {17,18, 15,20, 12,21, 8,21, 5,20, 3,18, 3,16, 4,14, 5,13, 7,12, 13,10, 15,9, 16,8, 17,6, 17,3, 15,1, 12,0, 8,0, 5,1, 3,3};
static const signed char hd_T[]       = {8,21, 8,0, -50,0, 1,21, 15,21};
static const signed char hd_U[]       = {4,21, 4,6, 5,3, 7,1, 10,0, 12,0, 15,1, 17,3, 18,6, 18,21};
static const signed char hd_V[]       = {1,21, 9,0, -50,0, 17,21, 9,0};
static const signed char hd_W[]       = {2,21, 7,0, -50,0, 12,21, 7,0, -50,0, 12,21, 17,0, -50,0, 22,21, 17,0};
static const signed char hd_X[]       = {3,21, 17,0, -50,0, 17,21, 3,0};
static const signed char hd_Y[]       = {1,21, 9,11, 9,0, -50,0, 17,21, 9,11};
static const signed char hd_Z[]       = {17,21, 3,0, -50,0, 3,21, 17,21, -50,0, 3,0, 17,0};
static const signed char hd_lbrack[]  = {4,14, 4,-7, -50,0, 4,14, 7,14, -50,0, 4,-7, 7,-7};
static const signed char hd_bslash[]  = {4,0, 18,17};
static const signed char hd_rbrack[]  = {9,14, 9,-7, -50,0, 6,14, 9,14, -50,0, 6,-7, 9,-7};
static const signed char hd_caret[]   = {6,15, 11,21, 16,15};
static const signed char hd_under[]   = {0,-2, 16,-2};
static const signed char hd_grave[]   = {6,16, 5,15, 4,13, 4,11, 5,10, 6,11, 5,12};
static const signed char hd_a[]       = {14,13, 13,15, 11,16, 8,16, 6,15, 5,13, 5,11, 6,9, 9,8, 13,7, 14,5, 14,4, 13,2, 11,1, 8,1, 6,2, 5,4, -50,0, 14,16, 14,1};
static const signed char hd_b[]       = {4,21, 4,0, -50,0, 4,14, 6,16, 8,17, 11,17, 13,16, 15,14, 16,11, 16,8, 15,5, 13,3, 11,2, 8,2, 6,3, 4,5};
static const signed char hd_c[]       = {15,14, 14,16, 12,17, 9,17, 7,16, 5,14, 4,11, 4,8, 5,5, 7,3, 9,2, 12,2, 14,3, 15,5};
static const signed char hd_d[]       = {15,21, 15,0, -50,0, 15,14, 13,16, 11,17, 8,17, 6,16, 4,14, 3,11, 3,8, 4,5, 6,3, 8,2, 11,2, 13,3, 15,5};
static const signed char hd_e[]       = {3,9, 14,9, 15,11, 15,13, 14,15, 12,16, 9,16, 7,15, 5,13, 4,11, 4,8, 5,5, 7,3, 9,2, 12,2, 14,3, 15,5};
static const signed char hd_f[]       = {10,21, 8,20, 7,18, 7,0, -50,0, 4,14, 11,14};
static const signed char hd_g[]       = {15,14, 13,16, 11,17, 8,17, 6,16, 4,14, 3,11, 3,8, 4,5, 6,3, 8,2, 11,2, 13,3, 15,5, -50,0, 15,17, 15,-4, 14,-6, 12,-7, 9,-7, 7,-6};
static const signed char hd_h[]       = {4,21, 4,0, -50,0, 4,13, 6,15, 8,16, 11,16, 13,15, 14,13, 14,0};
static const signed char hd_i[]       = {3,16, 4,15, 5,16, 4,17, 3,16, -50,0, 4,13, 4,0};
static const signed char hd_j[]       = {5,16, 6,15, 7,16, 6,17, 5,16, -50,0, 6,13, 6,-4, 5,-6, 3,-7};
static const signed char hd_k[]       = {4,21, 4,0, -50,0, 14,13, 4,3, -50,0, 8,7, 15,0};
static const signed char hd_l[]       = {4,21, 4,0};
static const signed char hd_m[]       = {4,13, 4,0, -50,0, 4,10, 7,13, 9,14, 12,14, 14,13, 15,10, 15,0, -50,0, 15,10, 18,13, 20,14, 23,14, 25,13, 26,10, 26,0};
static const signed char hd_n[]       = {4,13, 4,0, -50,0, 4,10, 7,13, 9,14, 12,14, 14,13, 15,10, 15,0};
static const signed char hd_o[]       = {8,16, 6,15, 4,13, 3,11, 3,8, 4,5, 6,3, 8,2, 11,2, 13,3, 15,5, 16,8, 16,11, 15,13, 13,15, 11,16, 8,16};
static const signed char hd_p[]       = {4,13, 4,-7, -50,0, 4,11, 6,13, 8,14, 11,14, 13,13, 15,11, 16,8, 16,5, 15,3, 13,1, 11,0, 8,0, 6,1, 4,3};
static const signed char hd_q[]       = {15,13, 13,14, 11,14, 8,14, 6,13, 4,11, 3,8, 3,5, 4,3, 6,1, 8,0, 11,0, 13,1, 15,3, -50,0, 15,14, 15,-7};
static const signed char hd_r[]       = {4,13, 4,0, -50,0, 4,10, 5,12, 7,14, 9,15, 12,15};
static const signed char hd_s[]       = {14,13, 13,15, 10,16, 7,16, 4,15, 3,13, 4,11, 6,10, 11,9, 13,8, 14,6, 14,5, 13,3, 10,2, 7,2, 4,3, 3,5};
static const signed char hd_t[]       = {5,21, 5,4, 6,1, 8,0, 10,0, -50,0, 2,14, 9,14};
static const signed char hd_u[]       = {4,13, 4,4, 5,1, 7,0, 10,0, 12,1, 15,4, -50,0, 15,13, 15,0};
static const signed char hd_v[]       = {2,13, 8,0, -50,0, 14,13, 8,0};
static const signed char hd_w[]       = {3,13, 7,0, -50,0, 11,13, 7,0, -50,0, 11,13, 15,0, -50,0, 19,13, 15,0};
static const signed char hd_x[]       = {3,13, 14,0, -50,0, 14,13, 3,0};
static const signed char hd_y[]       = {2,13, 8,0, -50,0, 14,13, 8,0, 6,-4, 4,-6, 2,-7};
static const signed char hd_z[]       = {14,13, 3,0, -50,0, 3,13, 14,13, -50,0, 3,0, 14,0};
static const signed char hd_lbrace[]  = {9,14, 8,13, 7,11, 7,9, 8,8, 9,7, 8,6, 7,4, 7,2, 8,1, 9,0};
static const signed char hd_pipe[]    = {4,14, 4,-3};
static const signed char hd_rbrace[]  = {5,14, 6,13, 7,11, 7,9, 6,8, 5,7, 6,6, 7,4, 7,2, 6,1, 5,0};
static const signed char hd_tilde[]   = {3,6, 3,8, 4,10, 6,11, 8,11, 10,10, 14,8, 16,8, 18,9, 19,11};
static const signed char hd_del[]     = {0,0};

static const HersheyGlyph hershey[96] = {
  HERSHEY_GLYPH(0,  8,  hd_space),
  HERSHEY_GLYPH(5,  5,  hd_excl),
  HERSHEY_GLYPH(4,  8,  hd_dquote),
  HERSHEY_GLYPH(4,  9,  hd_hash),
  HERSHEY_GLYPH(4,  9,  hd_percent),
  HERSHEY_GLYPH(4,  13, hd_amp),
  HERSHEY_GLYPH(5,  5,  hd_squote),
  HERSHEY_GLYPH(5,  7,  hd_lparen),
  HERSHEY_GLYPH(5,  7,  hd_rparen),
  HERSHEY_GLYPH(5,  8,  hd_star),
  HERSHEY_GLYPH(4,  11, hd_plus),
  HERSHEY_GLYPH(4,  6,  hd_comma),
  HERSHEY_GLYPH(4,  9,  hd_minus),
  HERSHEY_GLYPH(4,  6,  hd_period),
  HERSHEY_GLYPH(4,  9,  hd_slash),
  HERSHEY_GLYPH(5,  9,  hd_0),
  HERSHEY_GLYPH(4,  8,  hd_1),
  HERSHEY_GLYPH(4,  9,  hd_2),
  HERSHEY_GLYPH(4,  9,  hd_3),
  HERSHEY_GLYPH(4,  9,  hd_4),
  HERSHEY_GLYPH(4,  9,  hd_5),
  HERSHEY_GLYPH(4,  9,  hd_6),
  HERSHEY_GLYPH(4,  9,  hd_7),
  HERSHEY_GLYPH(4,  9,  hd_8),
  HERSHEY_GLYPH(4,  9,  hd_9),
  HERSHEY_GLYPH(4,  6,  hd_colon),
  HERSHEY_GLYPH(4,  6,  hd_semicol),
  HERSHEY_GLYPH(4,  11, hd_lt),
  HERSHEY_GLYPH(4,  11, hd_eq),
  HERSHEY_GLYPH(4,  11, hd_gt),
  HERSHEY_GLYPH(4,  9,  hd_quest),
  HERSHEY_GLYPH(4,  17, hd_at),
  HERSHEY_GLYPH(0,  14, hd_A),
  HERSHEY_GLYPH(4,  13, hd_B),
  HERSHEY_GLYPH(4,  14, hd_C),
  HERSHEY_GLYPH(4,  13, hd_D),
  HERSHEY_GLYPH(4,  12, hd_E),
  HERSHEY_GLYPH(4,  12, hd_F),
  HERSHEY_GLYPH(4,  15, hd_G),
  HERSHEY_GLYPH(4,  14, hd_H),
  HERSHEY_GLYPH(4,  8,  hd_I),
  HERSHEY_GLYPH(4,  11, hd_J),
  HERSHEY_GLYPH(4,  14, hd_K),
  HERSHEY_GLYPH(4,  12, hd_L),
  HERSHEY_GLYPH(4,  17, hd_M),
  HERSHEY_GLYPH(4,  14, hd_N),
  HERSHEY_GLYPH(4,  16, hd_O),
  HERSHEY_GLYPH(4,  13, hd_P),
  HERSHEY_GLYPH(4,  16, hd_Q),
  HERSHEY_GLYPH(4,  13, hd_R),
  HERSHEY_GLYPH(4,  14, hd_S),
  HERSHEY_GLYPH(2,  14, hd_T),
  HERSHEY_GLYPH(4,  14, hd_U),
  HERSHEY_GLYPH(1,  14, hd_V),
  HERSHEY_GLYPH(2,  18, hd_W),
  HERSHEY_GLYPH(3,  14, hd_X),
  HERSHEY_GLYPH(1,  13, hd_Y),
  HERSHEY_GLYPH(3,  14, hd_Z),
  HERSHEY_GLYPH(4,  7,  hd_lbrack),
  HERSHEY_GLYPH(4,  9,  hd_bslash),
  HERSHEY_GLYPH(4,  7,  hd_rbrack),
  HERSHEY_GLYPH(6,  11, hd_caret),
  HERSHEY_GLYPH(0,  9,  hd_under),
  HERSHEY_GLYPH(4,  7,  hd_grave),
  HERSHEY_GLYPH(3,  11, hd_a),
  HERSHEY_GLYPH(4,  12, hd_b),
  HERSHEY_GLYPH(3,  11, hd_c),
  HERSHEY_GLYPH(3,  12, hd_d),
  HERSHEY_GLYPH(3,  12, hd_e),
  HERSHEY_GLYPH(3,  8,  hd_f),
  HERSHEY_GLYPH(3,  12, hd_g),
  HERSHEY_GLYPH(4,  11, hd_h),
  HERSHEY_GLYPH(3,  5,  hd_i),
  HERSHEY_GLYPH(3,  6,  hd_j),
  HERSHEY_GLYPH(4,  11, hd_k),
  HERSHEY_GLYPH(4,  5,  hd_l),
  HERSHEY_GLYPH(4,  22, hd_m),
  HERSHEY_GLYPH(4,  12, hd_n),
  HERSHEY_GLYPH(3,  13, hd_o),
  HERSHEY_GLYPH(4,  12, hd_p),
  HERSHEY_GLYPH(3,  12, hd_q),
  HERSHEY_GLYPH(4,  9,  hd_r),
  HERSHEY_GLYPH(3,  12, hd_s),
  HERSHEY_GLYPH(2,  8,  hd_t),
  HERSHEY_GLYPH(4,  12, hd_u),
  HERSHEY_GLYPH(2,  11, hd_v),
  HERSHEY_GLYPH(2,  16, hd_w),
  HERSHEY_GLYPH(3,  11, hd_x),
  HERSHEY_GLYPH(2,  11, hd_y),
  HERSHEY_GLYPH(3,  11, hd_z),
  HERSHEY_GLYPH(5,  7,  hd_lbrace),
  HERSHEY_GLYPH(4,  5,  hd_pipe),
  HERSHEY_GLYPH(5,  7,  hd_rbrace),
  HERSHEY_GLYPH(3,  13, hd_tilde),
  HERSHEY_GLYPH(0,  8,  hd_del),
};

static void pen_draw_text(int ox, int oy, int size, std::string text) {
  double scale = size / 21.0;
  int cx = ox;
  for (int ci = 0; ci < (int)text.size(); ci++) {
    int ch = (int)(unsigned char)text[ci];
    if (ch < 32 || ch > 127) { cx += (int)(8 * scale); continue; }
    const HersheyGlyph &g = hershey[ch - 32];
    int advance = (int)((g.rbearing - g.lbearing) * scale);
    bool pendown = false;
    for (int i = 0; i < g.npts; i++) {
      int gx = g.data[i*2];
      int gy = g.data[i*2+1];
      if (gx == -50) {
        if (pendown) { act_on_line("pen up"); pendown = false; }
        continue;
      }
      int px = cx + (int)((gx - g.lbearing) * scale);
      int py = oy - (int)(gy * scale);
      if (!pendown) {
        act_on_line("pen down " + std::to_string(px) + " " + std::to_string(py));
        pendown = true;
      } else {
        act_on_line("fastpen move " + std::to_string(px) + " " + std::to_string(py));
      }
    }
    if (pendown) act_on_line("pen up");
    cx += advance + (int)scale;
  }
}
