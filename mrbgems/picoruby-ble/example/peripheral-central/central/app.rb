require 'ble'

class DemoCentral < BLE
  TARGET_NAME = "PicoRuby"

  def initialize
    # CYW43 is brought up by BLE#initialize, so the LED cannot be opened
    # before super.
    super(:central)
    @led = CYW43::GPIO.new(CYW43::GPIO::LED_PIN)
    @led_on = false
  end

  def heartbeat_callback
    @led.write((@led_on = !@led_on) ? 1 : 0)
  end

  def advertising_report_callback(adv_report)
    return unless adv_report.name_include?(TARGET_NAME)
    puts "Found `#{TARGET_NAME}` rssi: #{adv_report.rssi}. Connecting..."
    connect(adv_report)
  end
end

central = DemoCentral.new
# debug: goes through the scan kwarg, which assigns @debug itself.
central.scan(timeout_ms: 30_000, debug: true)

if central.services.empty?
  puts "No service discovered"
else
  central.services.each do |service|
    puts "service uuid32: 0x#{service[:uuid32]&.to_s(16)}"
    service[:characteristics].each do |characteristic|
      puts "  characteristic uuid32: 0x#{characteristic[:uuid32]&.to_s(16)} value: #{characteristic[:value].inspect}"
    end
  end
end
