// ==========================================
// GOOGLE APPS SCRIPT WEB APP FOR TOCHE RENO
// ==========================================
// This script acts as your database backend for customer reviews & photo attachments.
// It reads approved reviews and routes new review submissions (with optional photos) into a pending queue.
// Runs inside Google's cloud for 100% free hosting.

function doGet(e) {
  try {
    var ss = SpreadsheetApp.getActiveSpreadsheet();
    // Read from "Reviews Approved" tab, fallback to active sheet
    var sheet = ss.getSheetByName("Reviews Approved") || ss.getActiveSheet();
    
    // Check if sheet is empty and initialize 5 columns
    if (sheet.getLastRow() === 0) {
      sheet.appendRow(["Name", "Rating", "Comment", "Timestamp", "Image"]);
    }
    
    var rows = sheet.getDataRange().getValues();
    var reviews = [];
    
    // Skip header row
    for (var i = 1; i < rows.length; i++) {
      reviews.push({
        name: rows[i][0] || "Anonymous",
        rating: parseInt(rows[i][1]) || 5,
        comment: rows[i][2] || "",
        timestamp: rows[i][3] || new Date().toISOString(),
        image: rows[i][4] || ""
      });
    }
    
    // Reverse to show newest reviews first
    reviews.reverse();
    
    return ContentService.createTextOutput(JSON.stringify({ status: "success", data: reviews }))
      .setMimeType(ContentService.MimeType.JSON);
  } catch (error) {
    return ContentService.createTextOutput(JSON.stringify({ status: "error", message: error.toString() }))
      .setMimeType(ContentService.MimeType.JSON);
  }
}

function doPost(e) {
  try {
    var ss = SpreadsheetApp.getActiveSpreadsheet();
    
    // Parse JSON payload
    var rawContent = e.postData.contents;
    var data = JSON.parse(rawContent);
    
    // Check if it's a booking/estimate or a review submission
    if (data.type === "booking" || data.type === "estimate") {
      var sheet = ss.getSheetByName("Bookings") || ss.getActiveSheet();
      
      // Initialize 5 columns for Bookings
      if (sheet.getLastRow() === 0) {
        sheet.appendRow(["Name", "Email", "Phone", "Description", "Timestamp"]);
      }
      
      var name = data.name || "Anonymous";
      var email = data.email || "";
      var phone = data.phone || "";
      var message = data.message || "";
      var timestamp = new Date().toISOString();
      
      sheet.appendRow([name, email, phone, message, timestamp]);
      
      return ContentService.createTextOutput(JSON.stringify({ status: "success", message: "Booking logged successfully!" }))
        .setMimeType(ContentService.MimeType.JSON);
        
    } else {
      // Default: Review submission
      var sheet = ss.getSheetByName("Reviews Pending") || ss.getActiveSheet();
      
      // Initialize 5 columns for Reviews
      if (sheet.getLastRow() === 0) {
        sheet.appendRow(["Name", "Rating", "Comment", "Timestamp", "Image"]);
      }
      
      var name = data.name || "Anonymous";
      var rating = parseInt(data.rating) || 5;
      var comment = data.comment || "";
      var timestamp = new Date().toISOString();
      var image = data.image || "";
      
      sheet.appendRow([name, rating, comment, timestamp, image]);
      
      return ContentService.createTextOutput(JSON.stringify({ status: "success", message: "Review posted successfully to pending queue!" }))
        .setMimeType(ContentService.MimeType.JSON);
    }
  } catch (error) {
    return ContentService.createTextOutput(JSON.stringify({ status: "error", message: error.toString() }))
      .setMimeType(ContentService.MimeType.JSON);
  }
}
