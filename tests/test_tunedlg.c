/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * Unit tests of the dialog of the tuning. `test_tunedlg --close LINES COLS`
 * prints the cell "y x" of its close button, for the pseudo-terminal tests.
 */

#include "fixture.h"
#include "tunedlg.h"

enum { LINES_ = 30, COLS_ = 120, ESC = 27 };

static const struct sdr_gpd_receiver_state receiver = {
    .id = "fake:0001",
    .tuning = {.frequency = 100000000ULL, .rate = 2000000, .gain = 20},
    .limits = {.frequency_min = 24000000ULL,
	       .frequency_max = 1766000000ULL,
	       .rate_min = 225001,
	       .rate_max = 3200000,
	       .gain_min = 0,
	       .gain_max = 49.6},
};

static void type(sdr_gpd_tunedlg *d, const char *keys)
{
	for (; *keys; keys++)
		CHECK(sdr_gpd_tunedlg_key(d, *keys) == CTUI_DIALOG_OPEN);
}

static void test_frequency(void)
{
	struct sdr_gpd_tuning tuning = receiver.tuning;
	sdr_gpd_tunedlg d;

	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_FREQUENCY, &receiver);
	CHECK(d.open && d.error[0] == '\0');
	CHECK(d.input.value == 100 && d.input.min == 24 && d.input.max == 1766);
	CHECK(strcmp(d.range, "The centre of the band, from 24.000000 to "
			      "1766.000000 MHz.") == 0);
	type(&d, "433.92");
	CHECK(sdr_gpd_tunedlg_key(&d, '\n') == CTUI_DIALOG_ACCEPTED);
	/* The daemon answers: the dialog stays open until then. */
	CHECK(d.open);
	sdr_gpd_tunedlg_apply(&d, &tuning);
	CHECK(tuning.frequency == 433920000ULL);
	CHECK(tuning.rate == 2000000 && tuning.gain == 20);
	/* To the hertz. */
	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_FREQUENCY, &receiver);
	type(&d, "100.000001");
	sdr_gpd_tunedlg_apply(&d, &tuning);
	CHECK(tuning.frequency == 100000001ULL);
	/* The arrows step by 100 kHz. */
	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_FREQUENCY, &receiver);
	CHECK(sdr_gpd_tunedlg_key(&d, KEY_UP) == CTUI_DIALOG_OPEN);
	sdr_gpd_tunedlg_apply(&d, &tuning);
	CHECK(tuning.frequency == 100100000ULL);
	/* Nothing outside what the receiver accepts can be asked. */
	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_FREQUENCY, &receiver);
	type(&d, "5");
	sdr_gpd_tunedlg_apply(&d, &tuning);
	CHECK(tuning.frequency == 24000000ULL);
	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_FREQUENCY, &receiver);
	type(&d, "9999");
	sdr_gpd_tunedlg_apply(&d, &tuning);
	CHECK(tuning.frequency <= 1766000000ULL);
}

static void test_rate_and_gain(void)
{
	struct sdr_gpd_tuning tuning = receiver.tuning;
	sdr_gpd_tunedlg d;

	tuning.automatic = true;
	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_RATE, &receiver);
	CHECK(d.input.value == 2000000 && d.input.decimals == 0);
	type(&d, "1024000");
	sdr_gpd_tunedlg_apply(&d, &tuning);
	CHECK(tuning.rate == 1024000 && tuning.automatic);
	CHECK(tuning.frequency == 100000000ULL);

	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_GAIN, &receiver);
	CHECK(d.input.value == 20 && d.input.max == 49.6);
	type(&d, "33.5");
	sdr_gpd_tunedlg_apply(&d, &tuning);
	/* A gain that was asked is no more left to the receiver. */
	CHECK(tuning.gain == 33.5 && !tuning.automatic);
}

static void test_cancel_and_refusal(void)
{
	sdr_gpd_tunedlg d;

	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_GAIN, &receiver);
	CHECK(sdr_gpd_tunedlg_key(&d, ESC) == CTUI_DIALOG_CANCELLED);
	CHECK(!d.open);
	CHECK(sdr_gpd_tunedlg_key(&d, '\n') == CTUI_DIALOG_CANCELLED);
	/* Esc while typing puts the number back, and cancels after. */
	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_GAIN, &receiver);
	type(&d, "7");
	CHECK(sdr_gpd_tunedlg_key(&d, ESC) == CTUI_DIALOG_OPEN);
	CHECK(d.open && d.input.value == 20);
	CHECK(sdr_gpd_tunedlg_key(&d, ESC) == CTUI_DIALOG_CANCELLED);

	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_RATE, &receiver);
	sdr_gpd_tunedlg_refuse(&d, "a capture is running");
	CHECK(d.open && strcmp(d.error, "a capture is running") == 0);
	/* Another number is another question. */
	CHECK(sdr_gpd_tunedlg_key(&d, KEY_DOWN) == CTUI_DIALOG_OPEN);
	CHECK(d.error[0] == '\0');
}

static void test_mouse(void)
{
	sdr_gpd_tunedlg d;
	ctui_rect box;
	int y, x;

	CHECK(sdr_gpd_tunedlg_geometry(LINES_, COLS_, &box));
	CHECK(sdr_gpd_tunedlg_close_cell(LINES_, COLS_, &y, &x));
	CHECK(y == box.y && x > box.x && x < box.x + box.width);
	sdr_gpd_tunedlg_open(&d, SDR_GPD_TUNE_GAIN, &receiver);
	/* The wheel and the two ends of the field step the number. */
	CHECK(sdr_gpd_tunedlg_mouse(&d, y + 3, x, BUTTON4_PRESSED, LINES_,
				    COLS_) == CTUI_DIALOG_OPEN);
	CHECK(d.input.value == 21);
	sdr_gpd_tunedlg_mouse(&d, y, x, BUTTON5_PRESSED, LINES_, COLS_);
	sdr_gpd_tunedlg_mouse(&d, y, x, BUTTON5_PRESSED, LINES_, COLS_);
	CHECK(d.input.value == 19);
	sdr_gpd_tunedlg_mouse(&d, box.y + 3, box.x + 2, BUTTON1_PRESSED, LINES_,
			      COLS_);
	CHECK(d.input.value == 18);
	sdr_gpd_tunedlg_mouse(&d, box.y + 3, box.x + box.width - 3,
			      BUTTON1_PRESSED, LINES_, COLS_);
	CHECK(d.input.value == 19);
	/* A press elsewhere does nothing; one on the close button cancels. */
	CHECK(sdr_gpd_tunedlg_mouse(&d, box.y + 1, box.x + 4, BUTTON1_PRESSED,
				    LINES_, COLS_) == CTUI_DIALOG_OPEN);
	CHECK(d.open && d.input.value == 19);
	CHECK(sdr_gpd_tunedlg_mouse(&d, y, x, BUTTON1_PRESSED, LINES_, COLS_) ==
	      CTUI_DIALOG_CANCELLED);
	CHECK(!d.open);
	CHECK(sdr_gpd_tunedlg_mouse(&d, y, x, BUTTON1_PRESSED, LINES_, COLS_) ==
	      CTUI_DIALOG_CANCELLED);
	/* No room for a dialog. */
	CHECK(!sdr_gpd_tunedlg_close_cell(2, 8, &y, &x));
}

int main(int argc, char **argv)
{
	if (argc == 4 && strcmp(argv[1], "--close") == 0) {
		int y, x;

		if (!sdr_gpd_tunedlg_close_cell((int)strtol(argv[2], NULL, 10),
						(int)strtol(argv[3], NULL, 10),
						&y, &x))
			return 1;
		printf("%d %d\n", y, x);
		return 0;
	}
	test_frequency();
	test_rate_and_gain();
	test_cancel_and_refusal();
	test_mouse();
	if (failures)
		return 1;
	puts("tuning dialog tests passed");
	return 0;
}
