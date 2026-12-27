# How event categories are defined

The categories of [Hobday et
al. (2018)](https://doi.org/10.5670/oceanog.2018.205) count how many
times a day’s temperature exceeds the interval between the seasonal
climatology (`seas`) and the threshold (`thresh`): I Moderate (1 to 2x),
II Strong (2 to 3x), III Severe (3 to 4x) and IV Extreme (above 4x).
This article gives the rules heatwave3 applies since version 1.6.5.9000
where that definition leaves a choice, and the reason for each. They
were decided in [issue
\#32](https://github.com/robwschlegel/heatwave3/issues/32), and are the
same in R and Python, for heatwaves and cold-spells.

## The rules

The limits are `thresh + k * (thresh - seas)` for k = 0 to 3, rounded to
`roundVal` decimals (default 4). The daily files, the event table,
[`detect_event_array3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event_array3.md),
[`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
and
[`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md)
all use the same rule, so they agree with each other.

### No category without an interval

A day has no category when `thresh` is on the wrong side of `seas`, or
equal to it: at or below it for heatwaves, at or above it for
cold-spells. There is then no interval to count, and the limits run
backwards, so that almost any crossing would be category IV. Here the
threshold is reversed on the third day only:

\
`temp``   ``<-`` `[`c`](https://rdrr.io/r/base/c.html)`(``21.5``, ``21.5``, ``21.5``, ``21.5``, ``21.5``)`\
`seas``   ``<-`` `[`c`](https://rdrr.io/r/base/c.html)`(``20``, ``20``, ``20``, ``20``, ``20``)`\
`thresh`` ``<-`` `[`c`](https://rdrr.io/r/base/c.html)`(``21``, ``21``, ``19.5``, ``21``, ``21``)`\
[`detect_event_array3`](https://robwschlegel.github.io/heatwave3/reference/detect_event_array3.md)`(``temp``, ``seas``, ``thresh``, outputs ``=`` ``"category"``)`\
`#> [1] 1 1 0 1 1`

A climatology like this means that the baseline temperatures are
unusual. It occurs mostly under sea ice, where some analyses hold the
water near freezing and the temperature barely varies. A severity has no
meaning there. The difference is judged after rounding to `roundVal`
decimals.

### Days without a category count as gap days

These days count in the event’s duration, but in none of `p_moderate` to
`p_extreme`, as Hobday et al. (2018, Table 2) treat the gap days between
joined events. A 10-day event with 6 moderate days and 4 undefined days
is “I Moderate” with `p_moderate` = 60. An event with only undefined
days stays in the table, with category and percentages `NA` (missing in
Python).

### Days exactly on a limit

A day exactly on the 2x, 3x or 4x limit has the higher category. A day
exactly on the threshold has none, because detection requires the
threshold to be exceeded; within an event, this only concerns gap days.

\
[`detect_event_array3`](https://robwschlegel.github.io/heatwave3/reference/detect_event_array3.md)`(``temp ``=`` `[`c`](https://rdrr.io/r/base/c.html)`(``21.5``, ``22``, ``23``, ``24``, ``21.5``)``, seas ``=`` `[`rep`](https://rdrr.io/r/base/rep.html)`(``20``, ``5``)``,`\
`                    thresh ``=`` `[`rep`](https://rdrr.io/r/base/rep.html)`(``21``, ``5``)``, outputs ``=`` ``"category"``)`\
`#> [1] 1 2 3 4 1`

Hobday et al. (2018) do not say to which category such a day belongs.
This choice is that of heatwave3 1.3.1 and of the Python package
marineHeatWaves. Before, the daily categories and the event percentages
differed: five days exactly on 2x were each “I Moderate” in an event
that was “II Strong”.

### Heatwave or cold-spell is read from the file

When
[`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
computes categories for an event file without them, it reads the
direction that
[`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
recorded (the `coldSpells` attribute). For a file that does not record
it, set `coldSpells`; without it the function stops. Before, the
direction was guessed from the sign of `intensity_max`, for the whole
file at once, so a few events in one pixel with a reversed threshold
could give wrong categories in all the others.

[`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md)
reads the direction in the same way. Its `coldSpells` argument was
`FALSE` by default, so cold-spells lost their categories when it was not
set. For a file that does not record the direction it still assumes
heatwaves, and a value that contradicts the file is ignored with a
warning, so existing calls keep working.

## What the rules do not change

- Event detection, dates, durations, intensities and rates.
- How “no category” is stored: 0 in the files and in
  [`detect_event_array3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event_array3.md),
  `NA` from
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)
  and
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md).
  Undefined days have no code of their own; compare `seas` and `thresh`
  to find them.
- Category 5 (ice) of
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md),
  which depends only on `thresh` and `ice_thresh`, and so also covers
  undefined days.

A very small interval on the correct side of `seas` is still used, and
gives category IV for small anomalies. There is no minimum interval.

## Differences between versions

Where the threshold is reversed:

| Version | Daily category | Event category |
|----|----|----|
| 1.3.1 | I to IV, by `abs(thresh - seas)` | I to IV, by the same interval at the peak |
| 1.4.0 to 1.6.4, and heatwaveR 1.0.0 | IV on almost every event day | IV |
| 1.6.5 | IV, none on gap days | IV |
| Branch `afroce-daily-category` (1.5.0.1) | as 1.3.1 | IV |
| 1.6.5.9000 | none | from the event’s valid days, or none |

Category IV on these days came with version 1.4.0, which adopted the
limits of
[`heatwaveR::category()`](https://robwschlegel.github.io/heatwaveR/reference/category.html)
so that both packages gave the same results. It is unrelated to the way
cold-spells are computed: heatwaves are affected in the same way, and
inverting the signs of a cold-spell does not change its categories.

The interval of 1.3.1, `abs(thresh - seas)`, was not restored, because
it gives a severity where none is defined: a cold-spell day warmer than
the seasonal climatology was “I Moderate”. Results therefore differ by
design from a baseline made with 1.3.1 on these days. Where `seas` and
`thresh` are equal, 1.3.1 also gave no category.

heatwaveR 1.0.0 differs from all the rules above except the counting of
days without a category as gap days. Where the threshold is on the
correct side and no day is exactly on a limit, the categories are
identical to heatwaveR’s, except for an event at the very end of the
series, which heatwaveR can extend by a few gap days.

[`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
returns the categories stored in an event file as they are, so
regenerate daily files and event tables to apply the rules to earlier
results.
