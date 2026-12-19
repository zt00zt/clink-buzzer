// Clink Buzzer 綁帶杯套 v2（OpenSCAD）
// 一條綁帶繞杯身一圈，杯底完全不包。兩個零件盒套在綁帶上、可以滑動。
// 預設：綁帶用市售「背對背魔鬼氈綁帶」（寬 25mm），這裡只印兩個零件盒。
// 想連綁帶一起印（TPU、像錶帶一樣扣孔）：把 make_strap 改成 true。
//   注意：綁帶約 32 公分長，要大台的列印平台（或斜放）。
// 改完數字按 F6，再 File → Export → Export as STL。

make_strap = false;  // ★ true = 連綁帶一起印
strap_w    = 25;     // ★ 綁帶寬度（魔鬼氈買幾 mm 就填幾 mm）
strap_t    = make_strap ? 1.8 : 3;   // 綁帶厚度（魔鬼氈兩面黏起來約 3mm）

// 零件盒內部尺寸 [長（沿著綁帶）, 寬, 高]
board_box   = [26, 24, 9];   // XIAO + MPU6050 + 燈
battery_box = [40, 28, 7];   // 3.7V 300–400mAh 扁電池 + 開關 + 多的電線
wall = 1.6;
gap  = 0.6;                  // 盒子的綁帶通道比綁帶大多少（太緊滑不動就加大）

// 以下只有 make_strap = true 才用到
min_d     = 55;    // 最細的杯子直徑
max_d     = 90;    // 最粗的杯子直徑
hole_step = 6;     // 孔距
hole_d    = 4.2;
peg_d     = 3.8;
peg_h     = 3.5;

$fn = 48;
peg_x   = 14;
first_h = peg_x + PI * min_d;
last_h  = peg_x + PI * max_d;
strap_l = last_h + 22;

// 零件盒：底下是綁帶通道（可以滑動），上面是放零件的盒子，上方開口
module box(inner) {
  L = inner[0] + 2 * wall;
  W = max(inner[1], strap_w + gap) + 2 * wall;
  ch = strap_t + gap;
  difference() {
    cube([L, W, wall + ch + wall + inner[2]]);
    translate([-1, (W - strap_w - gap) / 2, wall]) cube([L + 2, strap_w + gap, ch]);
    translate([wall, (W - inner[1]) / 2, wall + ch + wall]) cube([inner[0], inner[1], inner[2] + 1]);
  }
}

// TPU 綁帶：尾端的孔扣在頭端的兩根凸柱上
module strap() {
  difference() {
    union() {
      cube([strap_l, strap_w, strap_t]);
      for (y = [strap_w / 3, 2 * strap_w / 3])
        translate([peg_x, y, 0]) cylinder(h = strap_t + peg_h, d = peg_d);
    }
    for (x = [first_h : hole_step : last_h], y = [strap_w / 3, 2 * strap_w / 3])
      translate([x, y, -1]) cylinder(h = strap_t + 2, d = hole_d);
  }
}

// 束環：扣好後套住多出來的尾巴
module keeper() {
  difference() {
    cube([8, strap_w + gap + 2 * wall, 2 * strap_t + gap + 2 * wall]);
    translate([-1, wall, wall]) cube([10, strap_w + gap, 2 * strap_t + gap]);
  }
}

box(board_box);
translate([40, 0, 0]) box(battery_box);
if (make_strap) {
  translate([0, 50, 0]) strap();
  translate([100, 0, 0]) rotate([0, -90, 0]) keeper();
}
