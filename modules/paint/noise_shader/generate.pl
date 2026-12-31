#!/usr/bin/env perl
# Makes ../paint_noise_shader.gen.h from FastNoiseLite.glsl, adapted to Godot's
# shader language, and the template noise.gdshader. Run it after changing either:
#   perl generate.pl
# With a folder as argument it also writes the adapted library there, for tests.
use strict;
use warnings;
use FindBin;

sub slurp {
	my ($name) = @_;
	open my $file, '<:raw', "$FindBin::Bin/$name" or die "$name: $!\n";
	local $/;
	return <$file>;
}

my $library = slurp('FastNoiseLite.glsl');
# The drawing above the version line is large and of no use in a project.
$library =~ s{^// \.'',.*?(?=^// VERSION)}{}ms or die "banner not found\n";
$library =~ s/^.*#define FNLfloat.*\n//mg;
$library =~ s/\bFNLfloat\b/float/g;
my $ported = slurp('opensimplex2s_2d.glsl');
$library =~ s{^float _fnlSingleOpenSimplex2S2D\(.*?^\}\n}{$ported}ms or die "function not found\n";
$library = "// FastNoiseLite's GLSL version, adapted to Godot's shader language by generate.pl.\n" . $library;

if (@ARGV) {
	open my $out, '>:raw', "$ARGV[0]/fastnoiselite.gdshaderinc" or die "$!\n";
	print $out $library;
	exit;
}

sub array {
	my ($name, $text) = @_;
	my @bytes = map { ord } split //, $text;
	my $code = "static const unsigned char ${name}[] = {\n";
	while (my @line = splice @bytes, 0, 20) {
		$code .= "\t" . join(', ', @line) . ",\n";
	}
	return $code . "\t0\n};\n";
}

open my $out, '>:raw', "$FindBin::Bin/../paint_noise_shader.gen.h" or die "$!\n";
print $out "// Made by noise_shader/generate.pl; do not edit.\n#pragma once\n\n",
		array('paint_fnl_shader_include', $library), "\n",
		array('paint_noise_shader_template', slurp('noise.gdshader'));
