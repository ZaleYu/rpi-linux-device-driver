// SPDX-License-Identifier: GPL-2.0
/*
 * KY-013 NTC hwmon consumer for the rpi_ads1115_iio learning driver.
 *
 * Conversion model (KY-013 nominal values):
 *   Vout -> Rntc = Rseries * (Vcc / Vout - 1)
 *   Rntc -> temperature using an R25=10k, Beta=3950 lookup table.
 *
 * Linux kernel code cannot use floating point or log(), so this driver uses
 * a precomputed resistance/temperature table and integer interpolation.
 */

#include <linux/device.h>
#include <linux/err.h>
#include <linux/hwmon.h>
#include <linux/iio/consumer.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

#define ADS1115_FULL_SCALE_MV       4096
#define ADS1115_POSITIVE_COUNTS     32768

struct ntc_point {
	long temp_mc;
	u32 resistance_ohm;
};

/* Generated from R25=10 kOhm and Beta=3950 K, in 5 degree steps. */
static const struct ntc_point ky013_table[] = {
	{  -40000, 401860 }, {  -35000, 281577 },
	{  -30000, 200204 }, {  -25000, 144317 },
	{  -20000, 105385 }, {  -15000,  77898 },
	{  -10000,  58246 }, {   -5000,  44026 },
	{       0,  33621 }, {    5000,  25925 },
	{   10000,  20175 }, {   15000,  15837 },
	{   20000,  12535 }, {   25000,  10000 },
	{   30000,   8037 }, {   35000,   6506 },
	{   40000,   5301 }, {   45000,   4348 },
	{   50000,   3588 }, {   55000,   2978 },
	{   60000,   2486 }, {   65000,   2086 },
	{   70000,   1760 }, {   75000,   1492 },
	{   80000,   1270 }, {   85000,   1087 },
	{   90000,    934 }, {   95000,    805 },
	{  100000,    698 }, {  105000,    606 },
	{  110000,    529 }, {  115000,    463 },
	{  120000,    407 }, {  125000,    359 },
};

struct rpi_ky013_hwmon {
	struct device *dev;
	struct iio_channel *temperature;
	u32 supply_uv;
	u32 series_ohm;
};

static int resistance_to_temp(u64 resistance, long *temp_mc)
{
	size_t i;

	if (resistance > ky013_table[0].resistance_ohm ||
	    resistance < ky013_table[ARRAY_SIZE(ky013_table) - 1].resistance_ohm)
		return -ERANGE;

	for (i = 0; i < ARRAY_SIZE(ky013_table) - 1; i++) {
		const struct ntc_point *cold = &ky013_table[i];
		const struct ntc_point *hot = &ky013_table[i + 1];
		u64 resistance_span;
		u64 resistance_offset;
		long temp_span;

		if (resistance > cold->resistance_ohm ||
		    resistance < hot->resistance_ohm)
			continue;

		resistance_span = cold->resistance_ohm - hot->resistance_ohm;
		resistance_offset = cold->resistance_ohm - resistance;
		temp_span = hot->temp_mc - cold->temp_mc;
		*temp_mc = cold->temp_mc +
			(long)div64_u64(resistance_offset * temp_span,
					    resistance_span);
		return 0;
	}

	return -ERANGE;
}

static int ky013_read_temperature(struct rpi_ky013_hwmon *data, long *temp_mc)
{
	u64 supply_mv = data->supply_uv / 1000;
	u64 resistance;
	int raw;
	u64 voltage_mv;
	int ret;

	ret = iio_read_channel_raw(data->temperature, &raw);
	if (ret < 0)
		return ret;
	if (raw <= 0 || raw >= ADS1115_POSITIVE_COUNTS)
		return -ERANGE;

	voltage_mv = div64_u64((u64)raw * ADS1115_FULL_SCALE_MV,
				 ADS1115_POSITIVE_COUNTS);
	if (!voltage_mv || voltage_mv >= supply_mv)
		return -ERANGE;

	resistance = div64_u64((u64)data->series_ohm *
				 (supply_mv - voltage_mv), voltage_mv);

	return resistance_to_temp(resistance, temp_mc);
}

static umode_t ky013_is_visible(const void *drvdata,
				enum hwmon_sensor_types type,
				u32 attr, int channel)
{
	if (type != hwmon_temp || channel != 0)
		return 0;
	if (attr == hwmon_temp_input || attr == hwmon_temp_label)
		return 0444;
	return 0;
}

static int ky013_read(struct device *dev, enum hwmon_sensor_types type,
		      u32 attr, int channel, long *val)
{
	struct rpi_ky013_hwmon *data = dev_get_drvdata(dev);

	if (type != hwmon_temp || channel != 0 || attr != hwmon_temp_input)
		return -EOPNOTSUPP;
	return ky013_read_temperature(data, val);
}

static int ky013_read_string(struct device *dev,
			     enum hwmon_sensor_types type, u32 attr,
			     int channel, const char **str)
{
	if (type != hwmon_temp || channel != 0 || attr != hwmon_temp_label)
		return -EOPNOTSUPP;
	*str = "KY013 Ambient";
	return 0;
}

static const struct hwmon_ops ky013_hwmon_ops = {
	.is_visible = ky013_is_visible,
	.read = ky013_read,
	.read_string = ky013_read_string,
};

static const struct hwmon_channel_info *ky013_hwmon_info[] = {
	HWMON_CHANNEL_INFO(temp, HWMON_T_INPUT | HWMON_T_LABEL),
	NULL,
};

static const struct hwmon_chip_info ky013_chip_info = {
	.ops = &ky013_hwmon_ops,
	.info = ky013_hwmon_info,
};

static int rpi_ky013_hwmon_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rpi_ky013_hwmon *data;
	struct device *hwmon;

	data = devm_kzalloc(dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;
	data->dev = dev;
	data->supply_uv = 3300000;
	data->series_ohm = 10000;

	of_property_read_u32(dev->of_node, "supply-microvolt",
			     &data->supply_uv);
	of_property_read_u32(dev->of_node, "series-resistor-ohm",
			     &data->series_ohm);
	if (data->supply_uv < 1000000 || data->supply_uv > 5500000 ||
	    data->series_ohm < 100 || data->series_ohm > 1000000)
		return dev_err_probe(dev, -EINVAL,
				     "invalid supply or series resistor\n");

	data->temperature = devm_iio_channel_get(dev, "temperature");
	if (IS_ERR(data->temperature))
		return dev_err_probe(dev, PTR_ERR(data->temperature),
				     "failed to obtain ADS1115 IIO channel\n");

	platform_set_drvdata(pdev, data);
	hwmon = devm_hwmon_device_register_with_info(dev, "rpi_ky013_hwmon",
						data, &ky013_chip_info, NULL);
	if (IS_ERR(hwmon))
		return dev_err_probe(dev, PTR_ERR(hwmon),
				     "failed to register hwmon device\n");

	dev_info(dev, "KY-013 hwmon ready: Vcc=%u uV, Rseries=%u ohm\n",
		 data->supply_uv, data->series_ohm);
	return 0;
}

static const struct of_device_id rpi_ky013_hwmon_of_match[] = {
	{ .compatible = "zale,rpi-ky013-hwmon" },
	{ }
};
MODULE_DEVICE_TABLE(of, rpi_ky013_hwmon_of_match);

static struct platform_driver rpi_ky013_hwmon_driver = {
	.probe = rpi_ky013_hwmon_probe,
	.driver = {
		.name = "rpi_ky013_hwmon",
		.of_match_table = rpi_ky013_hwmon_of_match,
	},
};
module_platform_driver(rpi_ky013_hwmon_driver);

MODULE_SOFTDEP("pre: rpi_ads1115_iio");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("KY-013 NTC hwmon consumer using ADS1115 IIO AIN0");
MODULE_LICENSE("GPL");
