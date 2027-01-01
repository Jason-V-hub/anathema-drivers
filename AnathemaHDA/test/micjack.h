// A microphone's jack beside a built-in microphone: a device while something is plugged in, and only then. macOS takes
// an external microphone before the built-in one, and recorded the silence of an empty jack (MacBookAir7,2, 12-30).
static AnathemaHDAEngine *micAt(int pin)
{
	for (int i = 0; i < dev->nInputs; i++) if (dev->inputs[i].pin == pin) return dev->engines[kAnaHDAInput + i];
	return nullptr;
}
static int allMicJacks(const Codec &m, const std::vector<int> &inside, const std::vector<int> &jacks)
{
	int tried = 0;
	if (inside.empty()) return 0;
	for (int pin : jacks) {
		auto start = [&](const char *name, bool plugged, int how = 0) {
			chip = m; who = std::string("microphone jack, ") + name; deaf = 0; for (auto &[n, w] : chip.n) w.plugged = false;
			Node &w = chip.n[pin]; w.plugged = plugged; if (how == 1) w.pin &= ~4u; if (how == 2) w.cfg |= 0x100; else w.cfg &= ~0x100u; if (how == 3) deaf = pin;
			newMachine(); bool r = ok(dev->initHardware(badPCI), "the driver does not start"); if (r) go(); return r;
		};
		auto inner = [&] { for (int p : inside) if (AnathemaHDAEngine *e = micAt(p)) { ok(e == dev->engines[kAnaHDAInput], "the built-in one is not the first"); return; } ok(false, "no built-in microphone"); };
		if (!(m.n.at(pin).pin & 4)) continue;
		if (!start("empty at the start", false)) continue;
		int index = -1; for (int i = 0; i < dev->nInputs; i++) if (dev->inputs[i].pin == pin) index = i;
		if (index < 0) continue;	// no converter hears it
		tried++; inner(); ok(!micAt(pin), "a device with nothing in it");
		go(); jackTo(pin, true); AnathemaHDAEngine *e = micAt(pin);
		if (ok(e, "no device after plugging in")) { ok(e->startAudioEngine() == 0 && hears(dev->inputs[index].adc, pin), "records silence"); inner(); }
		jackTo(pin, false); ok(!micAt(pin), "still a device after pulling it out while it records"); ok(!dev->inputs[index].adc, "its converter stays taken"); inner();
		event(pin, true); go(500); ok(!micAt(pin), "a loose plug makes devices come and go"); go(); ok(micAt(pin), "not back after the wait");
		sleepNow(chip.n[kLine].plugged); ok(micAt(pin), "gone after a sleep with it plugged in");
		chip.n[pin].plugged = false; sleepNow(chip.n[kLine].plugged); ok(!micAt(pin), "pulled out while asleep: still a device");
		chip.n[pin].plugged = true; sleepNow(chip.n[kLine].plugged); ok(micAt(pin), "plugged in while asleep: no device");
		if (start("plugged in at the start", true)) { ok(micAt(pin), "no device"); inner(); deaf = pin; jackTo(pin, true); ok(micAt(pin), "no answer takes the device away"); deaf = 0; }
		if (start("cannot tell", false, 1)) ok(micAt(pin), "no device: it could never be used");
		if (start("its defaults say it cannot tell", false, 2)) ok(micAt(pin), "no device: it could never be used");
		if (start("never an answer", false, 3)) { inner(); ok(!micAt(pin), "a device, and nobody knows of a plug"); }
		deaf = 0;
	}
	dev = nullptr;
	return tried;
}
