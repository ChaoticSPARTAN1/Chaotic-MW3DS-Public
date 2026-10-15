#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>

struct CompassAppearance
{
	int bottom = 0, scale = 100, barAlpha = 30, markerAlpha = 100, cityNames = 1;
	int locationLabel = 1, discovery = 1;
	int questHue = 0, questSaturation = 0, questBrightness = 100;
	int iconHue = 0, iconSaturation = 0, iconBrightness = 100;
	struct Field
	{
		const char* key;
		const char* label;
		int CompassAppearance::* value;
		int min, max, step, page;
	};
	static const Field* fields(int& count)
	{
		static const Field values[] = {
			{ "bottom", "Position", &CompassAppearance::bottom, 0, 1, 1, 0 },
			{ "scale", "Size", &CompassAppearance::scale, 50, 200, 5, 0 },
			{ "bar_alpha", "Bar opacity", &CompassAppearance::barAlpha, 0, 100, 5, 0 },
			{ "marker_alpha", "Marker opacity", &CompassAppearance::markerAlpha, 0, 100, 5, 0 },
			{ "city_names", "City names", &CompassAppearance::cityNames, 0, 1, 1, 0 },
			{ "location_label", "Location label", &CompassAppearance::locationLabel, 0, 1, 1, 1 },
			{ "discovery", "Discovery notice", &CompassAppearance::discovery, 0, 1, 1, 1 },
			{ "quest_hue", "Quest hue", &CompassAppearance::questHue, 0, 360, 5, 2 },
			{ "quest_saturation", "Quest saturation", &CompassAppearance::questSaturation, 0, 100, 5, 2 },
			{ "quest_brightness", "Quest brightness", &CompassAppearance::questBrightness, 0, 100, 5, 2 },
			{ "icon_hue", "Place hue", &CompassAppearance::iconHue, 0, 360, 5, 2 },
			{ "icon_saturation", "Place saturation", &CompassAppearance::iconSaturation, 0, 100, 5, 2 },
			{ "icon_brightness", "Place brightness", &CompassAppearance::iconBrightness, 0, 100, 5, 2 },
		};
		count = sizeof(values) / sizeof(values[0]);
		return values;
	}
	bool read(const char* line)
	{
		if (strncmp(line, "compass.", 8) != 0) return false;
		int count;
		const Field* options = fields(count);
		for (int i = 0; i < count; ++i)
		{
			const Field& field = options[i];
			size_t size = strlen(field.key);
			if (strncmp(line + 8, field.key, size) != 0 || line[8 + size] != '=') continue;
			const char* begin = line + 9 + size;
			char* end;
			long value = strtol(begin, &end, 10);
			if (end == begin) return true;
			while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') ++end;
			if (*end) return true;
			this->*field.value = value < field.min ? field.min : value > field.max ? field.max : (int)value;
			return true;
		}
		return true;
	}
	void write(FILE* file) const
	{
		int count;
		const Field* options = fields(count);
		for (int i = 0; i < count; ++i)
			fprintf(file, "compass.%s=%d\n", options[i].key, this->*options[i].value);
	}
};
